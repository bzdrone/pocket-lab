# Bash tab-completion for `pl`, `./scripts/pl`, and `scripts/pl`.
# Source from ~/.bashrc:
#   . "/path/to/pocket-lab/scripts/pl-completion.bash"

_PL_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"

_pl_trim_colon() {
  local cur="$1"
  if [[ "$cur" == *:* && "${COMP_WORDBREAKS-}" == *:* ]]; then
    local prefix="${cur%"${cur##*:}"}"
    local i
    for i in "${!COMPREPLY[@]}"; do
      COMPREPLY[i]="${COMPREPLY[i]#"$prefix"}"
    done
  fi
}

_pl_scenes() {
  local scenes="" f
  for f in "$_PL_ROOT"/scenes/*.scene "$_PL_ROOT"/games/*/scenes/*.scene; do
    [ -e "$f" ] || continue
    # Side Yard is a test fixture, not a game in the launcher.
    [[ "$f" == "$_PL_ROOT/scenes/side.scene" ]] && continue
    f="${f##*/}"
    scenes="$scenes ${f%.scene}"
  done
  printf '%s' "$scenes"
}

_pl_local_profiles() {
  local profiles="host client" d name
  for d in "$_PL_ROOT"/build/local-saves/*; do
    [ -d "$d" ] || continue
    name="${d##*/}"
    case " $profiles " in
      *" $name "*) ;;
      *) profiles="$profiles $name" ;;
    esac
  done
  printf '%s' "$profiles"
}

_pl_complete() {
  local cur="${COMP_WORDS[COMP_CWORD]}"
  local prev=""
  local idx=$((COMP_CWORD - 1))
  while (( idx >= 2 )) && [[ "${COMP_WORDS[idx]}" == ":" ]]; do
    cur="${COMP_WORDS[idx-1]}:${cur}"
    idx=$((idx - 2))
  done
  if (( idx >= 0 )); then
    prev="${COMP_WORDS[idx]}"
  fi

  local subcmd="${COMP_WORDS[1]-}"
  COMPREPLY=()

  if (( COMP_CWORD == 1 )); then
    COMPREPLY=( $(compgen -W "build test run afterparty party package copy create show check help" -- "$cur") )
    return
  fi

  case "$subcmd" in
    build)
      if (( COMP_CWORD == 2 )); then
        COMPREPLY=( $(compgen -W "windows debug retro web" -- "$cur") )
      fi
      ;;
    test)
      if (( COMP_CWORD == 2 )); then
        COMPREPLY=( $(compgen -W "windows debug" -- "$cur") )
      fi
      ;;
    package)
      if (( COMP_CWORD == 2 )); then
        COMPREPLY=( $(compgen -W "retro windows web" -- "$cur") )
      fi
      ;;
    copy)
      if (( COMP_CWORD == 2 )); then
        if [[ "$cur" == /* || "$cur" == .* ]]; then
          COMPREPLY=( $(compgen -d -- "$cur") )
        else
          COMPREPLY=( $(compgen -W "game login" -- "$cur") )
        fi
      elif [[ "${COMP_WORDS[2]-}" == "login" ]]; then
        case "$prev" in
          --from-dir|--ports)
            COMPREPLY=( $(compgen -d -- "$cur") )
            return
            ;;
        esac
        if (( COMP_CWORD == 3 )); then
          if [[ "$cur" == -* ]]; then
            COMPREPLY=( $(compgen -W "--from-dir --ports --replace" -- "$cur") )
          elif [[ "$cur" == /* || "$cur" == .* ]]; then
            COMPREPLY=( $(compgen -d -- "$cur") )
          else
            COMPREPLY=( $(compgen -W "handheld pc" -- "$cur") )
          fi
        elif [[ "$cur" == -* ]]; then
          COMPREPLY=( $(compgen -W "--from-dir --ports --replace" -- "$cur") )
        else
          COMPREPLY=( $(compgen -d -- "$cur") )
        fi
      else
        COMPREPLY=( $(compgen -d -- "$cur") )
      fi
      ;;
    create)
      if (( COMP_CWORD == 2 )); then
        COMPREPLY=( $(compgen -W "login" -- "$cur") )
        return
      fi
      if [[ "${COMP_WORDS[2]-}" == "login" ]]; then
        case "$prev" in
          --save-dir)
            COMPREPLY=( $(compgen -d -- "$cur") )
            return
            ;;
          --service-url)
            COMPREPLY=( $(compgen -W "http://127.0.0.1:8080" -- "$cur") )
            _pl_trim_colon "$cur"
            return
            ;;
          local-gs)
            if [[ "$cur" != -* ]]; then
              COMPREPLY=( $(compgen -W "$(_pl_local_profiles)" -- "$cur") )
              return
            fi
            ;;
        esac
        if (( COMP_CWORD == 3 )) && [[ "$cur" != -* ]]; then
          COMPREPLY=( $(compgen -W "handheld pc local-gs" -- "$cur") )
        else
          COMPREPLY=( $(compgen -W "--local-gs --service-url --save-dir --replace" -- "$cur") )
        fi
      fi
      ;;
    show|check)
      if (( COMP_CWORD == 2 )); then
        COMPREPLY=( $(compgen -W "login" -- "$cur") )
        return
      fi
      if [[ "${COMP_WORDS[2]-}" == "login" ]]; then
        case "$prev" in
          --save-dir|--ports)
            COMPREPLY=( $(compgen -d -- "$cur") )
            return
            ;;
        esac
        if (( COMP_CWORD == 3 )) && [[ "$cur" != -* ]]; then
          COMPREPLY=( $(compgen -W "all pc handheld" -- "$cur") )
        else
          COMPREPLY=( $(compgen -W "--save-dir --ports" -- "$cur") )
        fi
      fi
      ;;
    party)
      case "$prev" in
        --room-scene)
          COMPREPLY=( $(compgen -W "time_to_spare townsweep" -- "$cur") )
          return
          ;;
      esac
      if (( COMP_CWORD == 2 )) && [[ "$cur" != -* ]]; then
        COMPREPLY=( $(compgen -W "2 3 4 replay" -- "$cur") )
      else
        COMPREPLY=( $(compgen -W "--autoplay --room-scene --preset --service-url --gdb" -- "$cur") )
      fi
      ;;
    run|afterparty)
      case "$prev" in
        --scene)
          COMPREPLY=( $(compgen -W "$(_pl_scenes)" -- "$cur") )
          return
          ;;
        --save-dir)
          COMPREPLY=( $(compgen -d -- "$cur") )
          return
          ;;
        --service-url)
          COMPREPLY=( $(compgen -W "http://127.0.0.1:8080" -- "$cur") )
          _pl_trim_colon "$cur"
          return
          ;;
        --server-port|--wan-port)
          COMPREPLY=( $(compgen -W "6869 6870" -- "$cur") )
          return
          ;;
        --local-ip)
          COMPREPLY=( $(compgen -W "127.0.0.1" -- "$cur") )
          return
          ;;
        local-gs)
          if [[ "$cur" != -* ]]; then
            COMPREPLY=( $(compgen -W "$(_pl_local_profiles)" -- "$cur") )
            return
          fi
          ;;
      esac

      if [[ "$subcmd" == run && "${COMP_WORDS[2]-}" == web && $COMP_CWORD -gt 2 ]]; then
        if (( COMP_CWORD == 3 )) && [[ "$cur" != -* ]]; then
          COMPREPLY=( $(compgen -W "$(_pl_scenes)" -- "$cur") )
        else
          COMPREPLY=( $(compgen -W "--port --lan --online --no-open" -- "$cur") )
        fi
        return
      fi
      if [[ "$subcmd" == afterparty && $COMP_CWORD == 2 && "$cur" != -* ]]; then
        COMPREPLY=( $(compgen -W "local-gs" -- "$cur") )
      elif (( COMP_CWORD == 2 )) && [[ "$cur" != -* ]]; then
        COMPREPLY=( $(compgen -W "$(_pl_scenes) local-gs web" -- "$cur") )
      elif (( COMP_CWORD == 3 )) && [[ "${COMP_WORDS[2]-}" != "local-gs" ]] && [[ "${COMP_WORDS[2]-}" != -* ]] && [[ "$cur" != -* ]]; then
        COMPREPLY=( $(compgen -W "local-gs" -- "$cur") )
      else
        COMPREPLY=( $(compgen -W "--save-dir --service-url --server-port --wan-port --local-ip --headless --frames --fire --screenshot" -- "$cur") )
      fi
      ;;
  esac
}

complete -F _pl_complete pl ./scripts/pl scripts/pl
