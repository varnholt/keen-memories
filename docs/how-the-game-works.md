# Commander Keen 4: how the game works

A complete look inside "Secret of the Oracle" (id Software, 1991): rules, physics, timings, enemies, levels and secrets. Based on `KEEN4E.EXE`, the EGA version 1.4 in `DOSBOX_KEEN4.ZIP`.

## Contents

1. [The short version](#1-the-short-version)
2. [Units and time](#2-units-and-time)
3. [The engine](#3-the-engine)
4. [Keen: movement and physics](#4-keen-movement-and-physics)
5. [The stunner](#5-the-stunner)
6. [Game rules](#6-game-rules)
7. [Level mechanisms](#7-level-mechanisms)
8. [Enemies and hazards](#8-enemies-and-hazards)
9. [Friends and special characters](#9-friends-and-special-characters)
10. [World map and secrets](#10-world-map-and-secrets)
11. [Level guide](#11-level-guide)
12. [Files, graphics and music](#12-files-graphics-and-music)
13. [Cheats and hidden switches](#13-cheats-and-hidden-switches)
14. [Fun facts and bugs](#14-fun-facts-and-bugs)
15. [How this was checked](#15-how-this-was-checked)

## 1. The short version

- **Goal:** rescue eight council members. They are in eight different levels. The other levels are optional or hold something you need.
- **Everything is a small state machine.** Each creature is a list of poses. Every pose has a duration, a step size and up to three routines: think, touch and draw.
- **Time is 70 ticks per second.** Speeds are per tick, so the game runs equally fast on slow and quick PCs.
- **Easy mode changes gravity.** Keen falls more slowly and jumps about half a tile higher. Clips also hold 8 shots instead of 5.
- **Nothing dies.** Most enemies are stunned forever. Only two wake up again: the Eggbird and the Arachnut.
- **One enemy can be squashed:** the Skypest, with the pogo stick, while it sits and cleans itself.

## 2. Units and time

| Quantity | Value |
| --- | --- |
| Clock | 70 ticks per second (1 tick = 14.3 ms) |
| Position | 16 units per pixel, 256 units per tile |
| Tile | 16 x 16 pixels |
| Screen | 320 x 200 pixels, 20 x 12.5 tiles |
| Fastest frame rate | 35 per second (a frame lasts at least 2 ticks) |
| Slowest frame before the game slows down | 5 ticks (14 frames per second) |
| Demo recording and playback | fixed 3 ticks per frame |

To convert a speed: units per tick x 4.375 = pixels per second. A speed of 16 is 70 pixels per second.

## 3. The engine

### One frame, in order

1. Read the controls.
2. Wake objects near the screen. Objects more than 4 tiles outside it fall asleep, at a random moment.
3. Run each active object: advance its pose, think, move, collide with the level.
4. Move Keen along with the platform he stands on.
5. Test every pair of active objects for overlap and call their touch routines.
6. Check the tiles Keen overlaps: items, hazards, key sockets.
7. Draw what changed, scroll, update the score box.

### Objects

- At most 100 objects per level, including Keen and the score box.
- If the table is full, minor effects are silently dropped. Loading a level with too many objects stops the game with an error.
- Sleeping explains a familiar effect: enemies stay where they were until you come close. Platforms and mines never sleep.

### Pose types

| Type | Moves | Thinks |
| --- | --- | --- |
| step | in one jump when the pose ends | when the pose ends |
| slide | smoothly during the pose | when the pose ends |
| think | only by its own routine | every frame |
| step + think | in one jump at the end | every frame |
| slide + think | smoothly | every frame |

### Collision

- Each tile side (top, right, bottom, left) has its own wall type. A platform you can jump up through is solid only on top.
- The top can also be one of six slopes: half height or full height, in both directions.
- Objects stand on slopes with the middle of their body, not their edges.
- Movement per frame is capped at just under one tile, so nothing passes through a floor.
- Special floor types: deadly floors and pole holes.

### Camera

- **Sideways:** Keen moves freely between tile 9 and tile 12 of the screen. Beyond that the camera follows.
- **Up and down:** the camera aims to keep Keen's feet on line 140 of 200. It eases there when he stands, and mostly stays still while he jumps.
- It always keeps at least 32 pixels between Keen's feet and the top or bottom edge.
- Looking up or down scrolls 1 pixel per tick. Keen's feet can go as low as line 167 or as high as line 33.
- **Leaving a level sideways wins it.** There is no exit object: crossing the left or right scroll limit is the finish.

## 4. Keen: movement and physics

### Speeds

| Action | Units per tick | Pixels per second |
| --- | --- | --- |
| Walk, flat ground | 24 | 105 |
| Walk, gentle slope | 24 +/- 4 | 88 to 123 |
| Walk, steep slope | 24 +/- 8 | 70 to 140 |
| Top speed in the air and on the pogo | 24 | 105 |
| Climb a pole | 8 | 35 |
| Slide down a pole | 24 | 105 |
| Fastest fall | 70 | 306 |
| Swim kick | 18 | 79 |

Downhill is faster, uphill is slower.

### Jumping

| Rule | Value |
| --- | --- |
| Launch speed | 40 units per tick (175 pixels per second) |
| Hold time | up to 18 ticks (0.26 s) with no gravity at all |
| Release early | the hold ends at once and gravity starts |
| Gravity, Normal and Hard | +4 every second tick (about 612 pixels per second squared) |
| Gravity, Easy | +3 every second tick (about 459 pixels per second squared) |
| Running jump starts at | 16 units per tick sideways, not the full 24 |
| Steering in the air | +2 every second tick |
| No direction pressed | slows by 1 every second tick |
| Hitting your head on a flat ceiling | upward speed becomes 0, jump ends |

### Jump heights

Calculated by replaying the rules tick by tick. The small range depends on whether the jump starts on an even or odd tick.

| Move | Normal and Hard | Easy | Air time (Normal / Easy) |
| --- | --- | --- | --- |
| Tap jump | 25 to 28 px (1.7 tiles) | 33 to 36 px (2.2 tiles) | 0.59 s / 0.79 s |
| Full jump | 68 to 70 px (4.4 tiles) | 76 to 78 px (4.9 tiles) | 1.03 s / 1.24 s |
| Pogo, no button | 41 to 49 px (3 tiles) | 42 to 51 px (3.2 tiles) | 0.89 s / 1.01 s |
| Pogo, jump held | 105 to 108 px (6.8 tiles) | 117 to 120 px (7.5 tiles) | 1.30 s / 1.53 s |
| First pogo hop, jump held | 123 to 126 px (7.9 tiles) | not calculated | 1.36 s |
| Jump off a pole | 18 to 19 px (1.2 tiles) | not calculated | 0.54 s |

Air time means back to the starting height.

### Pogo

- Bounce speed is 48 units per tick, with a lift phase of 24 ticks (0.34 s).
- Holding jump removes gravity during the whole lift. Without it, gravity acts for the first 15 ticks.
- The first hop gets a free extra 18 pixels. That is why a pogo started from the ground reaches higher than later bounces.
- Steering is half as strong as in a normal jump, and there is no slowing down when you let go.
- Pressing pogo again in the air returns to a normal fall.

### Ledges

- Keen grabs a ledge only while falling and pressing towards it.
- The ledge tile must be solid on top and on the side facing Keen, with an empty tile above it.
- He hangs for 12 ticks, then waits. Up, or towards the wall, climbs. Down, or away, drops.
- Climbing takes 46 ticks (0.66 s): four poses of 10 ticks and a final one of 6.

### Poles

- Press up or down in front of a pole to grab it.
- After jumping off, Keen cannot grab a pole for 19 ticks (0.27 s).
- A pole jump is weak: speed 20 for 10 ticks, and 8 sideways.
- He can shoot left, right, up and down from a pole.
- Mushrooms, Arachnuts and Berkeloids kill Keen on a pole. Platforms and Bounders knock him off.

### Dropping through floors

Look down and press jump. It works only on floors that are solid on top and nowhere else, with no wall in the tile below.

### Standing still

| Wait | What Keen does |
| --- | --- |
| 200 ticks (2.9 s) | looks up for 0.9 s |
| 300 more (4.3 s) | looks at you and shrugs, or drops his trousers on a moon tile |
| 700 more (10 s) | sits down and reads a book, one page per 300 ticks (4.3 s) |

The timer does not run on a moving platform.

### Swimming (Well of Wishes only)

- Each press of jump is a kick to speed 18 in the pressed direction.
- Every 8 ticks the water slows Keen and the pressed direction adds 2.
- He sinks slowly when idle, at about speed 4.
- A bubble appears about every 60 ticks. It is only decoration: there is no air limit.
- Keen cannot shoot under water.

### Dying

Keen flies up at speed 40 and right at speed 16, through everything, until he leaves the screen. One of two death poses is picked at random.

## 5. The stunner

| Rule | Value |
| --- | --- |
| Shot speed | 64 units per tick (280 pixels per second) |
| Delay on the ground or a pole | shot leaves after 9 ticks (0.13 s), then 6 ticks to recover |
| Delay in the air | 9 + 1 ticks, then 6 to recover |
| Rate of fire | one shot per key press |
| Shots in flight | no fixed limit |
| Starting ammo | 5 |
| Clip | 8 on Easy, 5 on Normal and Hard |
| Hit flash | 24 ticks |

- Shots work slightly outside the screen: up to 10 tiles to the side and 6 up or down. They also hit sleeping enemies there.
- Shots pass through the round holes that poles run through.
- With no ammo you hear a click and nothing leaves the gun.

## 6. Game rules

| Item | Effect |
| --- | --- |
| Six kinds of sweets and drinks | 100, 200, 500, 1000, 2000, 5000 points |
| Lifewater Flask | extra life |
| Drop of water | 100 drops give an extra life |
| Clip | 5 or 8 shots |
| Red, yellow, blue, green gem | opens the matching socket |

- A new game starts with 3 lives and 5 shots.
- Extra lives by score come at 20,000 points, then 40,000, 80,000 and so on: the target doubles each time.
- Gems are lost when you leave a level or die.
- After a death you choose "Try Again" or "Exit to Shadowlands". The level starts over completely.
- Some levels contain a mercy clip. It appears only if you arrive with fewer than 5 shots.

### What difficulty changes

| | Easy | Normal | Hard |
| --- | --- | --- | --- |
| Gravity for Keen | 75 % | 100 % | 100 % |
| Shots per clip | 8 | 5 | 5 |
| Enemies | base set | base set + extras | all |

Enemies are not faster or smarter on Hard. There are just more of them.

## 7. Level mechanisms

| Mechanism | How it behaves |
| --- | --- |
| Moving platform | 12 units per tick (52 px/s). Turns at invisible marker tiles. Up/down platforms stop if two markers are placed two tiles apart. |
| Falling platform | Sinks at 16 per tick under Keen. After 8 pixels it falls with full gravity, up to 15 pixels per frame. Empty again, it rises from the bottom at 32 per tick. |
| Platform switch | Adds or removes one invisible marker, which stops or frees a platform. |
| Bridge switch | Swaps a row of tiles to their "other" version, so the bridge appears or vanishes. |
| Gem socket | Keen steps up and places the gem by himself if he has it. The door opens in 3 steps of 10 ticks (0.43 s). |
| Doorway | Press up. Keen walks in for 45 ticks (0.64 s) and appears elsewhere in the same level. He cannot be hurt for 110 ticks (1.6 s). |
| Pole | Climb, slide, jump off, shoot. Can pass through floors with holes. |
| Deadly tile | Spikes, fire, tar and similar. Kills on overlap. |
| Dart shooter | One dart every 150 ticks (2.1 s) at 280 px/s, in one of four directions. |
| Miragia | On the world map the whole city fades in and out: 4.3 s there, 1.3 s fading, 4.3 s gone, 1.3 s fading. It will not appear while Keen stands on the spot. |
| Moon tile | Makes Keen moon the player. Works once per visit. |
| Pit | Falling out of the bottom kills you, even in god mode. |

Switches do not store a list of actions. The hidden map layer under each switch simply holds the coordinates of its target tile.

## 8. Enemies and hazards

### Overview

| Enemy | Speed (px/s) | Kills by | Stunner |
| --- | --- | --- | --- |
| Poison Slug | 35 | touch, slime | stunned forever |
| Lick | 70 or 140 in a hop | flame only | stunned forever |
| Wormmouth | 70 | bite only | stunned forever, but not while hiding |
| Mad Mushroom | does not travel | touch | absorbs shots |
| Bounder | 105 sideways | never | stunned forever |
| Eggbird | 80 walking, 70 flying | touch | wakes after 4.6 s |
| Arachnut | 93 | touch | wakes after 4.6 s |
| Skypest | up to 88 | touch, only in flight | shots only push it |
| Mimrock | 47 sneaking, 88 leaping | the leap | stunned, but not while posing as a rock |
| Treasure Eater | 88 in a hop | never | stunned forever |
| Thundercloud | up to 44 | lightning | immune |
| Berkeloid | 35 | touch, fireballs | absorbs shots |
| Inchworm | 19 | never | immune |
| Dopefish | 44, attacks at 140 | swallowing | Keen has no gun there |
| Schoolfish | up to 44 | never | - |
| Sprite | floats in place | touch, shots | - |
| Mine | 52 | touch | - |
| Dart | 280 | touch | - |

### Poison Slug

Walks back and forth and turns at edges and slopes. Every 16 ticks it has a 1 in 16 chance to turn to Keen and leave slime. That is about once every 3.7 seconds. The slime kills for 4.3 seconds, then fades for 0.9 seconds.

### Lick

Always hops towards Keen. More than 3 tiles away it makes long hops; closer, short ones. At flame range (about 1.5 to 2 tiles, on the same height) it breathes fire for 32 ticks (0.46 s). You are safe behind it, and touching it is harmless.

### Wormmouth

Slides along the ground as a small bump that cannot be shot. If Keen is more than 3 tiles away it sometimes stops and peeks left and right. That is the moment to shoot. Up close, facing Keen, it rises and bites for 48 ticks (0.69 s). Standing behind it is safe.

### Mad Mushroom

Bounces on one spot, always facing Keen: two small jumps (about 33 pixels), then a big one (about 96 pixels). Run under it during the third.

### Bounder

A harmless ball and a living lift. Stand on its left or right edge and it bounces that way. In the middle it bounces straight up. Alone, it jumps in place at least twice between random sideways hops. Even stunned, it is solid enough to stand on.

### Eggbird

Starts as an egg in some places. Touching or shooting the egg hatches it. The chick waits 1.7 seconds, then walks towards Keen, correcting its course every 28 ticks. If Keen stands at least 3 tiles higher, it flies up to him and lands again at his height. After a stun it sleeps 3.4 seconds, flickers for 1.1 and gets up.

### Arachnut

A fast walker that turns to face Keen every 24 ticks. It wakes on the same timing as the Eggbird, so stun it and leave.

### Skypest

Flies at random and changes direction by chance. Shots only push it away. When it lands on a floor it cleans itself for 400 ticks (5.7 s). In that time it is harmless, and one pogo landing squashes it for good.

### Mimrock

Poses as a rock. It sneaks closer only while you walk away with your back to it. Turn round and it freezes. Within 4 tiles it leaps, then bounces once and turns back into a rock.

### Treasure Eater

Never hurts you. It eats your items. It jumps straight up if an item is within 3 tiles above it. With nothing to do and nowhere to go, it vanishes in smoke (1.1 s) and appears at the next loose item. If none are left it disappears for good. It can also eat a loose key gem, which can make a level impossible to finish.

### Thundercloud

Asleep until Keen touches it. The touch itself is harmless. It wakes for 1.4 seconds, then follows him for the rest of the visit. When he is below it, within 4 tiles, it lines up and flashes for 40 ticks (0.57 s). Then lightning strikes for 48 ticks (0.69 s). The flash is your warning to move.

### Berkeloid

A living flame that floats up and down by one tile and patrols its floor. It turns to Keen by chance and throws a fireball at 210 px/s, mostly when he is on its level. The ball leaves 0.5 seconds after the arm goes up. The remains burn for another 1.5 seconds. Some throws are completely random and make no sound.

### Dopefish

Follows Keen slowly. On contact with Keen or a Schoolfish it lunges at 140 px/s, swallows, waits 0.9 seconds, burps for 1.7 and swims back to where it was. Every Schoolfish near you is therefore a decoy: a feeding Dopefish cannot hurt you.

### Schoolfish

They follow Keen using exactly the same rules as the Dopefish, but are harmless.

### Sprite

Floats in place. When Keen reaches its height it turns, aims for 0.57 seconds, checks again and gets ready for another 0.57. Then it fires at 280 px/s. Leave its height while it aims and it does not shoot.

### Mine

Moves on fixed tracks with the same code as the platforms.

## 9. Friends and special characters

- **Council member:** walks slowly and stops to think. Touch him while standing on the ground to finish the level.
- **Princess Lindsey:** gives two hints. In Hillville she says swimming gear is hidden in Miragia. In the Chasm of Chills she says the way to the Pyramid of the Forbidden lies under the Pyramid of the Moons.
- **The janitor:** the "council member" in the Pyramid of the Forbidden is only the janitor. He does not count.
- **Inchworms and the Foot:** see the next section.

## 10. World map and secrets

- Keen walks at 105 px/s and swims at 70 px/s.
- Water is blocked until you own the wetsuit from Miragia. Then you can swim to the Isle of Tar, the Isle of Fire and the Well of Wishes.
- A finished level gets a flag, thrown along a precomputed curve of 30 points.

### The secret level

1. In the Pyramid of the Moons there are 12 Inchworms. They slowly crawl towards Keen.
2. Stand still so all 12 overlap. The game counts touches per frame: one worm must touch the other 11 at once.
3. They turn into a giant Foot in a puff of smoke.
4. Touch the Foot. It carries Keen across the map to the Pyramid of the Forbidden, a flight of 4 seconds.
5. A second Foot inside that pyramid carries him back in 2 seconds.

### How a game ends

```mermaid
flowchart LR
  A[World map] --> B[Enter level]
  B -->|walk out sideways| C[Flag on the map]
  B -->|touch council member| D[Rescued +1]
  B -->|touch the Foot| A
  B -->|die| E{Lives left?}
  C --> A
  D -->|fewer than 8| A
  D -->|8 rescued| F[Ending and high score]
  E -->|yes| G[Try again or leave]
  E -->|no| H[Game over]
  G --> A
  G --> B
```

## 11. Level guide

Counted from the map file. "N+" appears on Normal and Hard, "H" only on Hard. Points are the sum of all point items. The counts include everything placed in the map, whether or not it is easy to reach.

| # | Level | Size (tiles) | Enemies (N+ / H = extra) | Special | Gems | Lives | Drops | Points |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 1 | Border Village | 112 x 63 | Bounder 2, Lick 0 (+2 H), Poison Slug 2 (+1 N+) | 1 falling platform | - | 7 | 30 | 8,600 |
| 2 | Slug Village | 146 x 44 | Wormmouth 0 (+5 H), Skypest 2, Bounder 4, Lick 0 (+2 N+) (+3 H), Mad Mushroom 1, Poison Slug 4 (+2 N+) (+4 H) | 1 moving platform | - | 0 | 73 | 33,800 |
| 3 | The Perilous Pit | 60 x 84 | Skypest 0 (+1 H), Bounder 1, Lick 0 (+1 N+) (+4 H), Mad Mushroom 3, Poison Slug 0 (+1 N+) (+3 H) | council member, 2 moving platforms, 1 falling platform | red, blue | 2 | 53 | 18,100 |
| 4 | Cave of the Descendents | 165 x 80 | Skypest 1 (+7 H), Lick 0 (+1 N+) (+3 H), Mimrock 3, Mad Mushroom 7, Poison Slug 1 (+4 H) | council member, 5 moving platforms, 8 falling platforms | red, yellow | 2 | 112 | 81,900 |
| 5 | Chasm of Chills | 120 x 102 | Thundercloud 7, Egg 2, Eggbird 0 (+1 N+) (+1 H), Lick 3 (+4 N+) (+5 H), Mimrock 3, Mad Mushroom 3, Poison Slug 2 (+4 N+) (+8 H) | Princess Lindsey, 2 moving platforms, 1 falling platform | - | 1 | 116 | 57,100 |
| 6 | Crystalus | 80 x 124 | Skypest 0 (+2 N+) (+5 H), Egg 1, Eggbird 0 (+1 N+) (+2 H), Lick 0 (+3 N+) (+1 H), Mad Mushroom 5, Poison Slug 3 (+14 N+) (+3 H) | council member, mercy clip, 6 moving platforms, 7 falling platforms | red, yellow, blue, green | 0 | 0 | 89,100 |
| 7 | Hillville | 150 x 44 | Skypest 0 (+6 H), Inchworm 2, Bounder 1, Mimrock 3, Mad Mushroom 2, Poison Slug 0 (+2 N+) (+8 H) | Princess Lindsey, 5 moving platforms | - | 1 | 25 | 33,100 |
| 8 | Sand Yego | 88 x 89 | Wormmouth 0 (+2 H), Skypest 0 (+7 N+) (+4 H), Mimrock 7, Arachnut 2 (+8 H), Mad Mushroom 1, Poison Slug 5 (+7 N+) (+7 H) | mercy clip, 3 moving platforms, 2 falling platforms | green | 1 | 79 | 56,900 |
| 9 | Miragia | 84 x 75 | Wormmouth 0 (+1 N+) (+4 H), Skypest 0 (+2 N+) (+3 H), Mad Mushroom 5, Poison Slug 8 (+10 N+) | wetsuit, mercy clip, 4 moving platforms, 1 falling platform | - | 1 | 64 | 54,500 |
| 10 | Lifewater Oasis | 58 x 93 | Wormmouth 0 (+1 N+) (+2 H), Skypest 0 (+1 H), Thundercloud 1, Lick 0 (+1 H), Mimrock 2, Poison Slug 2 (+4 N+) | council member, mercy clip, 6 moving platforms, 6 falling platforms | green | 5 | 128 | 21,100 |
| 11 | Pyramid of the Moons | 100 x 100 | Inchworm 12, Lick 1 (+5 N+) (+4 H), Arachnut 1 (+1 H), Poison Slug 1 (+1 N+) (+2 H), Dart shooter 30 | moon tiles, 2 moving platforms | yellow | 1 | 37 | 63,500 |
| 12 | Pyramid of Shadows | 100 x 99 | Skypest 0 (+4 N+) (+4 H), Lick 0 (+3 N+) (+2 H), Poison Slug 7 (+11 N+) (+1 H), Dart shooter 4 (+8 N+) (+4 H) | council member, mercy clip, 1 moving platform, 8 falling platforms | blue | 8 | 57 | 33,000 |
| 13 | Pyramid of the Gnosticene Ancients | 100 x 112 | Skypest 0 (+2 N+) (+5 H), Lick 0 (+5 N+) (+1 H), Treasure Eater 4, Poison Slug 6 (+13 N+) (+5 H), Dart shooter 0 (+7 H) | council member, mercy clip, 5 moving platforms, 1 falling platform | red, green | 4 | 68 | 21,800 |
| 14 | Pyramid of the Forbidden | 100 x 90 | Skypest 4 (+6 N+) (+3 H), Lick 6 (+5 N+), Mad Mushroom 1, Poison Slug 9 (+12 N+) (+1 H), Dart shooter 1 (+5 N+) | Foot, janitor, 7 moving platforms, 4 falling platforms | red x2, yellow, blue, green | 2 | 94 | 77,300 |
| 15 | Isle of Tar | 112 x 92 | Wormmouth 5, Skypest 3, Mad Mushroom 1, Poison Slug 7 | mercy clip, 3 moving platforms, 15 falling platforms | red, yellow, blue | 2 | 95 | 28,800 |
| 16 | Isle of Fire | 140 x 46 | Berkeloid 1 (+2 N+) (+8 H), Mimrock 6, Poison Slug 5 (+8 N+) | council member, mercy clip, 8 moving platforms, 2 falling platforms | yellow, blue | 1 | 83 | 38,000 |
| 17 | Well of Wishes | 100 x 100 | Dopefish 2 (+4 N+) (+3 H), Schoolfish 24, Sprite 1 (+4 N+) (+12 H), Mine 13 | council member | - | 1 | 0 | 20,600 |
| 18 | Megarocket | 24 x 17 | - | mercy clip | - | 0 | 0 | 0 |

- **The eight council members** are in The Perilous Pit, Cave of the Descendents, Crystalus, Lifewater Oasis, Pyramid of Shadows, Pyramid of the Gnosticene Ancients, Isle of Fire and Well of Wishes.
- In all there are 1,114 drops (worth 11 lives), 39 Lifewater Flasks and 737,200 points.
- Crystalus holds the most points (89,100) and no drops at all.

## 12. Files, graphics and music

| File | Content |
| --- | --- |
| `KEEN4E.EXE` | the game, packed with LZEXE 0.91 (105 KB, 252 KB unpacked) |
| `EGAGRAPH.CK4` | all graphics, Huffman-compressed |
| `GAMEMAPS.CK4` | all levels, compressed twice (run-length and "Carmack" copy compression) |
| `AUDIO.CK4` | sounds and music |
| `CONFIG.CK4` | settings and high scores |

- **Graphics:** 16 colours, 115 pictures, 397 sprites, 1,296 background tiles and 2,916 foreground tile slots.
- **Levels:** three layers each. Background, foreground (which also holds the walls) and a hidden layer with objects and link coordinates.
- **Drawing:** only changed tiles are redrawn. Together with hardware scrolling this gave smooth scrolling on slow PCs.
- **Sound:** 52 effects, each stored for PC speaker and AdLib.

| Music (internal name) | Levels |
| --- | --- |
| SHADOWS | world map |
| KICKPANT | Border Village, Crystalus |
| OASIS | Slug Village, The Perilous Pit, Hillville, Megarocket |
| TOOHOT | Cave of the Descendents, Chasm of Chills, all four pyramids, Isle of Tar, Isle of Fire |
| VEGGIES | Sand Yego, Miragia, Lifewater Oasis, Well of Wishes |
| WONDER | council member and janitor conversations |

## 13. Cheats and hidden switches

| Keys | Effect |
| --- | --- |
| B + A + T | all gems, 99 shots, one extra life |
| E + N + D | jumps to the final rescue and the ending |
| A + 2 + Enter | switches on the debug keys below |
| F10 + G | god mode |
| F10 + I | 99 of each gem, 99 shots, wetsuit, 3,000 points |
| F10 + J | jump again in mid-air, without limit |
| F10 + N | walk through walls |
| F10 + W | warp to level 1 to 18 |
| F10 + S | slow motion |
| F10 + V | add 0 to 8 extra screen waits per frame |
| F10 + E | finish the level |
| F10 + D | record a demo |
| F10 + B | border colour |
| F10 + C, M, T, Y | object count, memory, sprite viewer, wall types |
| F10 + Z | lose all lives |
| F9 | boss key: shows a fake `C:>` prompt until Esc |

The menu also hides a complete second game, Paddle War. It is a Pong clone and the first to 21 points wins.

## 14. Fun facts and bugs

- **The high score screen is a level.** It is map 19 and has a Skypest, a Slug, a Mimrock and a Bounder walking about.
- **You can enter your own spaceship.** The Bean-with-Bacon Megarocket is level 18. It contains nothing but a mercy clip if you are low on ammo.
- **The underwater council member** speaks with bubbles: "Ggoh thig you sogh mg fgor regscuing mgge!"
- **Typos shipped in the game:** "Keen plummets into the The Perilous Pit" and "Keen move silently in the Pyramid of Shadows".
- **Default high scores** name the makers: Jason Blochowiak, Adrian Carmack, John Carmack, Tom Hall and John Romero.
- **Leftovers of the editor:** the program still knows `TED5.EXE`, id's level editor, and can be launched from it.
- **A tiny typing slip shaped the pogo.** The code wants to add a little gravity while you hold jump, but `!i & 3` was written instead of `!(i & 3)`. In practice there is none, so the held pogo flies higher than planned.
- **A door can win the level.** In rare cases Keen enters a doorway without moving up. The game then reads a wrong target, sends him to position 0,0 and counts the level as finished.
- **Platforms push from below.** One check has a missing minus sign, so hitting a Bounder from underneath is not handled as intended.
- **Slow PCs change behaviour slightly.** Some flying enemies think twice in a frame when their pose changes.
- **Unused parts:** a landing routine for the Eggbird and a pose for turning Inchworms into the Foot were written but never run.

## 15. How this was checked

- **REA** identified and opened the unpacked program. Its Windows version cannot analyse 16-bit DOS code, so the analysis itself was done with the Ghidra installation that REA uses, run directly. It decompiled 803 functions; 2 failed.
- **Names** come from the [reconstructed Keen 4-6 source](https://github.com/sparky4/keen4-6) by K1n9_Duk3. It is unofficial, so its numbers were compared with the program.
- **Timings:** all 367 pose records compared (duration, step size, order) are identical in the program.
- **Key numbers:** for jumping, pogo, gravity, swimming, platforms and most enemies, the important constants were found in the matching routine of the program. So were the item, clip and slope tables. This checks the numbers, not every line of logic.
- **From the source only:** the remaining rules, such as camera limits, cheat keys, random chances and most of the bugs in section 14.
- **Levels** were counted directly from the game's map file.
- **Not done:** the game was not played or recorded for this paper. Jump heights are calculated, not measured on screen.
