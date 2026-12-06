# Roadmap

The roadmap is a direction, not a promise of release dates. Milestones are completed only when their acceptance criteria are met.

## M0 — Project foundation
- [x] Create the public repository and document the project goals.
- [ ] Establish and verify the source-code and asset licensing policy.
- [ ] Choose the engine/rendering integration after a documented comparison.
- [ ] Add a reproducible CMake build and basic automated tests.
- [ ] Record third-party dependencies, versions, licenses, and upstream links.

## M1 — Flight sandbox
- [ ] Load one test bird model with a documented rig.
- [ ] Implement controllable flight in a simple test scene.
- [ ] Model lift, drag, gravity, thrust, and stall behavior.
- [ ] Add deterministic physics tests for core aerodynamic calculations.
- [ ] Capture baseline CPU/GPU timings on a documented test machine.

**Acceptance:** one bird can take off, glide, turn, stall, recover, and land in a repeatable test scene.

## M2 — Bird character pipeline
- [ ] Define a shared bird asset specification.
- [ ] Import a detailed pigeon model with materials and skeleton.
- [ ] Add wing, tail, neck, and leg animation.
- [ ] Add LODs and a performance budget for feathers.
- [ ] Document asset provenance and license for every imported file.

## M3 — Physical interactions and combat
- [ ] Add collision handling between birds and the environment.
- [ ] Prototype contact-based aerial attacks and defensive maneuvers.
- [ ] Add damage states that affect flight behavior.
- [ ] Add recovery, forced landing, and ground movement.

## M4 — AI and flocks
- [ ] Basic bird navigation and obstacle avoidance.
- [ ] Flocking behavior with bounded CPU cost.
- [ ] Species-specific behavior profiles.
- [ ] Wildlife activity and simple ecosystem interactions.

## M5 — Open world
- [ ] World streaming and spatial partitioning.
- [ ] First small outdoor biome.
- [ ] Terrain, vegetation, water, weather, and wind.
- [ ] LOD/HLOD and streaming performance tests.
- [ ] Save/load of player and world state.

## M6 — Multiplayer research
- [ ] Define authoritative simulation boundaries.
- [ ] Prototype synchronization of player flight.
- [ ] Measure bandwidth and latency behavior.
- [ ] Document anti-cheat and server-hosting requirements.

## Current priority

**M0 first, then M1.** The project will not start by building a huge map. A convincing and performant flight model is the core risk and must be proven in a small sandbox first.
