#pragma once

#include <coroutine>
#include <cstdlib>
#include <optional>
#include <utility>

namespace pocket {

// A coroutine that returns one T: work that may have to wait, written as if
// it didn't. It runs nothing until another Task awaits it or start() is
// called, then runs on that thread until it waits for something that isn't
// ready. Whatever it waits for resumes it. Destroying a Task drops the work
// where it stands, along with any Task it was awaiting.
//
// The caller's arguments must outlive the work, so take them by value.
template <class T>
class Task {
public:
    struct promise_type;
    using Handle = std::coroutine_handle<promise_type>;

    struct promise_type {
        std::optional<T> value;
        std::coroutine_handle<> waiting;  // the Task that awaits this one

        struct ReturnToWaiting {
            bool await_ready() const noexcept { return false; }
            std::coroutine_handle<> await_suspend(Handle finished) const noexcept {
                const auto waiting = finished.promise().waiting;
                return waiting ? waiting : std::noop_coroutine();
            }
            void await_resume() const noexcept {}
        };

        Task get_return_object() { return Task(Handle::from_promise(*this)); }
        std::suspend_always initial_suspend() const noexcept { return {}; }
        ReturnToWaiting final_suspend() const noexcept { return {}; }
        void return_value(T result) { value = std::move(result); }
        [[noreturn]] void unhandled_exception() const { std::abort(); }  // built without exceptions
    };

    Task(Task&& other) noexcept : handle_(std::exchange(other.handle_, nullptr)) {}
    Task& operator=(Task&& other) noexcept {
        if (this != &other) {
            if (handle_) handle_.destroy();
            handle_ = std::exchange(other.handle_, nullptr);
        }
        return *this;
    }
    ~Task() {
        if (handle_) handle_.destroy();
    }

    void start() { handle_.resume(); }
    bool is_done() const { return handle_.done(); }
    T take_result() { return std::move(*handle_.promise().value); }  // once done

    // For co_await.
    bool await_ready() const noexcept { return false; }
    std::coroutine_handle<> await_suspend(std::coroutine_handle<> waiting) {
        handle_.promise().waiting = waiting;
        return handle_;
    }
    T await_resume() { return take_result(); }

private:
    explicit Task(Handle handle) : handle_(handle) {}

    Handle handle_;
};

}  // namespace pocket
