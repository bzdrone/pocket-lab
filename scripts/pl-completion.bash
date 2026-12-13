# Bash tab-completion for `pl` and `scripts/pl`.
# Source from ~/.bashrc:
#   . "/path/to/pocket-lab/scripts/pl-completion.bash"

_PL_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"

_pl_complete() {
  local cur="${COMP_WORDS[COMP_CWORD]}"
  local subcmd="${COMP_WORDS[1]-}"
  COMPREPLY=()

  if (( COMP_CWORD == 1 )); then
    COMPREPLY=( $(compgen -W "build test run retro package package-windows copy copy-login help" -- "$cur") )
    return
  fi

  case "$subcmd" in
    build|test)
      if (( COMP_CWORD == 2 )); then
        COMPREPLY=( $(compgen -W "windows-native windows-debug native-debug native-release handheld-arm64" -- "$cur") )
      fi
      ;;
    run)
      if (( COMP_CWORD == 2 )) && [[ "$cur" != -* ]]; then
        local scenes="" f
        for f in "$_PL_ROOT"/scenes/*.scene "$_PL_ROOT"/games/*/scenes/*.scene; do
          [ -e "$f" ] || continue
          if [[ "$f" == "$_PL_ROOT/games/wheels_up/scenes/wheels_up_flight.scene" ]]; then
            # Advertise the short alias, or let the full scene supply it.
            [[ -f "$_PL_ROOT/games/wheels_up/scenes/wheels_up.scene" ]] || scenes="$scenes wheels_up"
            continue
          fi
          f="${f##*/}"
          scenes="$scenes ${f%.scene}"
        done
        COMPREPLY=( $(compgen -W "$scenes" -- "$cur") )
      else
        COMPREPLY=( $(compgen -W "--headless --frames --fire --screenshot" -- "$cur") )
      fi
      ;;
    copy)
      if (( COMP_CWORD == 2 )); then
        COMPREPLY=( $(compgen -d -- "$cur") )
      fi
      ;;
    copy-login)
      if [[ "$cur" == -* ]]; then
        COMPREPLY=( $(compgen -W "--replace" -- "$cur") )
      else
        COMPREPLY=( $(compgen -d -- "$cur") )
      fi
      ;;
  esac
}

complete -F _pl_complete pl ./scripts/pl scripts/pl
