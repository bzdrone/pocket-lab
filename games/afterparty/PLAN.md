# Afterparty Tag plan

See [README](README.md) for the playable rules and controls.

## Decisions

- Start with one local player and five bots. Use the same kit mount for
  every member. Reuse the kit's firing and scoring events, but keep the
  first-contact rally rule, foam collisions and bot lane choices here.
  None requires a vehicle body, vehicle navigation or a network session.
- Keep the overhead floor fixed and the angled sprites upright. Quantize
  the drawing, not movement. Measure gait by distance and test contacts
  at the feet. Auto-aim lets one stick handle dodging.
- Keep persona choices separate from combat stats. Narration reads the
  two actual participants after contact; a miss cannot generate a tag.

## Playtest questions

- Can a new player read the target brackets, react to a fan and use the
  road case? Compare stationary fire with moving across lanes on a pad.
- Does the pause after each tag leave enough time to read the feed
  without slowing down a first-to-three match?
- Listen for loop joins, the balance of simultaneous shots and the
  transition from the winning tag to the encore.
- Revisit separate aiming, team selection and multiplayer only after
  testing the local rules. Direct-launch replay recording is not wired
  up; the existing session format has eight visited-scene bits in use.
