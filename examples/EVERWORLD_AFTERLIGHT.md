# EVERWORLD: AFTERLIGHT

A single-player 2D exploration and puzzle-survival game written in Lites.

## Run

From the repository root:

\`\`\`sh
lites run examples/everworld_afterlight.li
\`\`\`

Build a standalone native application:

\`\`\`sh
lites build examples/everworld_afterlight.li
\`\`\`

## Controls

| Input | Action |
|---|---|
| WASD / Arrow keys | Move |
| SHIFT | Dash |
| SPACE | Pulse; temporarily disrupt nearby guardians |
| E | Restore a beacon or enter the portal |
| 1 / 2 / 3 | Buy upgrades while near the central hub |
| P / ESC | Pause |
| ENTER | Start / restart |
| D | Change difficulty on the title screen |
| H | Open the field guide |

## Objective

Explore a procedurally generated 64 × 48 tile world. Collect energy fragments, spend three fragments at each of the four ancient beacons, disrupt the Warden with pulse attacks, then return to the central portal.

The central hub offers three upgrades: extended pulse range, improved dash drive, and an additional hull point. Water slows movement. Guardians patrol and pursue the player; pulses stun them, while the dash helps the player escape.

## Systems used

The game uses Lites enums and match/case, functions, loops, typed arrays/lists, boolean lists, maps, bitwise upgrade flags, math and seeded procedural generation, text conversion/splitting/joining, time, file persistence, generated images, per-pixel drawing, image copying/filtering/comparison, keyboard and mouse input, 2D canvas drawing, and synthesized sound.

The map, character artwork, effects, interface, and sound effects are generated at runtime. The project has no external asset or library dependency.

This is a 2D game built against the current Lites runtime. It does not claim to use unsupported 3D rendering, GPU compute, networking, multithreading, or advanced audio.
