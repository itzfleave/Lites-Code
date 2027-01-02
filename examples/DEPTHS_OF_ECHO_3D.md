# DEPTHS OF ECHO

A first-person ray-cast maze game written in Lites.

## Run

From the Lites repository root:

\`\`\`bat
lites run examples\depths_of_echo_3d.li
\`\`\`

Build a standalone native executable:

\`\`\`bat
lites build examples\depths_of_echo_3d.li
\`\`\`

## Controls

| Key | Action |
|---|---|
| W / S | Move forward / backward |
| A / D | Strafe left / right |
| Left / Right arrows | Turn |
| SHIFT | Dash |
| SPACE | Pulse to stun the Echo Stalker at close range |
| P / ESC | Pause |
| ENTER | Start / restart |
| 1 / 2 / 3 | Select Calm / Standard / Nightmare at the title screen |

## Objective

Collect at least five of the six Echo Shards, avoid the Echo Stalker, and reach the gate at the end of the maze. The maze has a generated wall layout and a guaranteed connected route network.

## Rendering approach

Lites currently provides 2D drawing rather than a built-in 3D renderer. This game implements a first-person software ray caster: each screen column casts a ray into a tile map, calculates perpendicular wall depth, projects wall slices into perspective, and stores a depth buffer to hide collectible/enemy/gate billboards behind walls. It runs in a 1920×1080 window with 320 ray columns.

The game uses Lites math, arrays/lists, maps, seeded random generation, file persistence, keyboard input, canvas drawing, and synthesized sound. No external assets or libraries are required.
