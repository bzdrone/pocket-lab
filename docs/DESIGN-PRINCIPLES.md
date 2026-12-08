# Design principles

Use these principles to review system designs, including gameplay,
engine code, tools, and interfaces. They apply to both the people
building and maintaining a system and the people using it. Concrete
architecture, conventions, and implementation plans belong in the
projects that use them.

## Orthogonality

Keep choices independent when they change for different reasons. A new
way to issue a command should not require rewriting the rule that
executes it. A change to presentation should not change the simulation
it displays. Use a boundary where it makes either side easier to change
or test on its own, not just to add another layer.

**Review:** If one requirement changes, what else must change, and why?

## Elegance

Use the smallest mechanism that covers the real cases. A common case
should not have to configure concepts it does not use. Before adding a
flag, a framework, or a new abstraction, try the straightforward design
and check it against another concrete use. Elegance is clarity of the
whole design, not cleverness or the fewest lines of code.

**Review:** What is the simpler alternative, and what real case rules it out?

## DRY (Don't Repeat Yourself)

Give each shared rule or fact one authoritative home. Other systems can
read it, derive views from it, or keep a cache without becoming another
authority. Reuse behaviour that must change together; don't merge things
that only happen to look alike today. For example, a HUD can show a
cooldown without implementing the firing rule again.

**Review:** If this rule changes, how many places must be updated correctly?

## Efficiency

Spend runtime resources and development effort where they improve the
result. Avoid needless work, but don't trade a clear design for an
unmeasured speedup. Identify the relevant budget (frame time, memory,
bandwidth, setup time, or another cost) and measure in a representative
workload before making a costly optimization.

**Review:** What cost matters here, and what evidence says the design meets it?

## Minimum cognitive load

- **For developers:** use consistent terms, visible ownership,
  and one clear way to do common things. In code and docs for game
  authors, say engine, kit and game rather than PLE terms (see
  [which terms when](PLE-DOMAIN.md#terms)). A maintainer should be able to
  trace a request to its result without holding unrelated machinery in
  mind.
- **For players and other users:** keep controls predictable, make the
  current state and the result of an action visible when they matter,
  and remove unnecessary steps or things to remember. Preserve the
  interesting decisions; remove the bookkeeping needed to make them.

**Review:** Can a new maintainer explain how it works, and can a new user
work out what they can do and what just happened?

### Function-name grammar

A caller should be able to tell what a function does from the grammar
of its name:

| Role | Grammar | Example |
|---|---|---|
| Command | Verb, then object, then an optional qualifier | `equip_weapon` |
| Value query | Say what value is read | `get_active_weapon` |
| Yes/no query | Ask a question with *is*, *has*, or *can* | `can_fire` |
| Notification | Name what already happened, not what should happen | `on_weapon_equipped` |

For commands, use **subject → verb → object**, followed by any
qualifier. In a method call the receiver is the subject:
`tank.set_drive_input(...)` reads as “tank sets drive input.” Don't
repeat the receiver in the method name. Keep this order consistent
across commands.

Use the same verb for the same operation. Don't give a call that changes
game state a query name. These examples show grammar, not casing:
follow the project's naming conventions and keep names required by an
engine API.

**Review:** Can a caller tell whether the function acts, answers, or
reports an event without reading its body?

## Applying the principles

For a design review, name the behaviour and its users, compare the
simplest viable alternatives, and use the questions above to explain the
choice. Scale the evidence to the decision: a code path or focused test
for a small change, profiling for a performance trade-off, or a
playtest for an interaction. Distinguish what was observed from what is
still expected. If principles pull in different directions, state the
trade-off and what would make us revisit it. A short explanation is
better than a checklist that nobody uses.

## Comparing project copies

Each project keeps its own `docs/DESIGN-PRINCIPLES.md` so the guidance is
available without another checkout. Keep the headings of shared
principles aligned so changes are easy to compare:

```sh
git diff --no-index -- path/to/first/docs/DESIGN-PRINCIPLES.md path/to/second/docs/DESIGN-PRINCIPLES.md
```

Borrow useful changes in either direction after review; neither copy is
upstream. Keep project-specific examples and decisions in the relevant
project docs. If the principles themselves differ deliberately, say why
rather than forcing the copies back into sync.
