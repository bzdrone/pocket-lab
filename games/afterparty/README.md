# Boy Band Brawl: Afterparty Tag

A single-player, offline 3v3 foam-tag match on a 720×480 rehearsal stage.
Pick **Boy Band Brawl: Afterparty Tag** on the main menu, use `pl afterparty`
(or `pl run afterparty`), or start the executable with `--scene afterparty`.

## Play

| Action | Keyboard | Gamepad |
| --- | --- | --- |
| Navigate the builder | Arrows or WASD | D-pad |
| Pick, start or rematch | Enter | South face button |
| Reset the builder or rebuild after a match | E | North face button |
| Move | Arrows or WASD | Left stick or D-pad |
| Fire repeatedly | Hold Space | Hold south face button |
| Review tags on the results screen | Up/down or mouse wheel | D-pad up/down |
| Pause | Esc | Start |

Choose a stage role, two **different** traits and an offstage habit for
Latch. Select the first trait again to clear it. Accepting all five
prompts without moving the cursor starts a match as the quiet, wise
producer who labels every cable. The choices change the card, commentary
and MVP presentation, not the weapon or movement stats.

You control Latch. Five bots play the other members:

| Kit | House Kites (mint rings) | Static Comets (amber chevrons) |
| --- | --- | --- |
| Foam popper, single shot | Latch | Zip |
| Ribbon fan, three-way spread | Kettle | Fizz |
| Padded baton, short reach | Purl | Noon |

Your popper aims at the nearest visible opponent. Brackets turn mint
when the target is in range. Shots travel in a straight line and don't
track, so move across a firing lane to dodge. The road case blocks both
movement and foam; teammates block movement but not friendly shots.

The first tag ends the rally. After the hit burst (about a third of a
second), play resumes. The latest tag stays beside the weapon meter until
the next point. It shows just the two names, **TAGGED** and a one-liner.

First team to three wins. The results screen shows the MVP and a scrollable
tag history, newest first. Scroll down for earlier points. Each entry
includes the score at the time, the weapon, both portraits, roles and
traits, and the original one-liner. The MVP is the winning team's top
scorer, preferring the final shooter on a tie for first. Rematch keeps
your persona and clears the history.

## Implementation

- [Scene](scenes/afterparty.scene): case, spawn anchors, speed and score goal.
- [Round](round.cpp): floor movement, bot decisions, line of sight and contacts.
  The shared [Weapon and WeaponMount](../../src/features/vehicle_combat.h)
  supply active weapon data, shot intervals and cooldowns for all six members.
  Shots carry their original owner, team and weapon ID through contact.
- [Scene node](afterparty.cpp): builder, rallies, music and effects.
  [Events and Score](../../src/game/common.h) connect a tag to the team score.
- [Presentation](presentation.cpp): eight headings, distance-based gait,
  depth sorting, cards, feed and results. Art uses the foot pivot even in
  a reaction pose. The sprites do not define collision bounds.

Asset credits, licenses and checksums:
[sprites](../../assets/sprites/afterparty/README.md),
[effects](../../assets/sfx/afterparty/README.md),
[music](../../assets/music/afterparty/README.md).

After building, run `ctest --test-dir BUILD_DIR -R 'afterparty|menu_tests' --output-on-failure`.
The [game tests](../../tests/afterparty_tests.cpp) exercise weapons, cover,
attribution, commentary, scoring, feed timing, history scrolling and rematches. The
menu test also enters and exits through the pause menu.
