# Initial aerodynamic flight model

The first flight-model module is in the `src/simulation/aerodynamics.*`. It is a dependency-free C++20 library so the scalar reference and its tests can be built without initializing SDL, Vulkan, or Jolt.

## Units

All values use SI units:

- Position: metres (m)
- Velocity: metres per second (m/s)
- Mass: kilograms (kg)
- Forces: newtons (N)
- Angles: radians
- Time: seconds (s)
- Air density: kilograms per cubic metre (kg/m^3)

## Force model

Relative airflow and dynamic pressure are calculated as:

    V_air = V_ground - V_wind
    q     = 0.5 * rho * |V_air|^2

The prototype calculates:

    Lift       = q * wing_area * lift_coefficient
    Wing drag  = q * wing_area * (profile_drag + induced_drag)
    Induced    = lift_coefficient^2 / (pi * aspect_ratio * Oswald_efficiency)
    Body drag  = q * frontal_area * parasite_drag_coefficient
    Thrust     = body_forward * max_wing_thrust * wingbeat_command
    Weight     = mass * gravity

The lift coefficient rises approximately linearly with angle of attack until the configured stall angle. Beyond it, the initial model applies a simple post-stall falloff and marks the telemetry as stalled. This is a tunable gameplay approximation, not CFD or a validated biological model of a particular bird species.

Pitch, roll, and yaw inputs apply configurable control torques against simple angular damping. Linear movement uses semi-implicit Euler integration. The `FixedStepClock` in `src/simulation/fixed_step_clock.*` accumulates variable frame time and calls a simulation callback at a fixed frequency; the application uses 120 Hz. It caps catch-up work to avoid a spiral of death, reports discarded time, and exposes an interpolation alpha for rendering. `FlightSandbox` owns the clock, clamps live controls, advances the aerodynamic state, and interpolates previous/current state for rendering. Individual flight steps over 0.1 seconds are rejected.

## Current limitations

- Wingbeat is currently an average thrust control, not a time-resolved wing-stroke force simulation. A deterministic 6 Hz phase drives the visible wing animation and is interpolated for rendering, but that animation does not yet deform the aerodynamic model.
- `FlightAnimationStateController` selects IDLE, FLAP, GLIDE, or STALL from aerodynamic telemetry and the smoothed wingbeat envelope, with separate enter/exit thresholds to prevent flicker. It also consumes takeoff/landing contact events and holds those one-shot states until the matching clip completes.
- `FlightSandbox` enables an infinite flat ground plane by default; the lower-level `step_flight` API leaves it disabled unless configured. Ground contact clamps the bird to the configured clearance and removes downward velocity; rolling resistance slows the ground run. Ground throttle drives forward/reverse acceleration, ground steering changes heading, Q/E control bounded nose pitch to build lift for takeoff, and lateral friction suppresses sideways sliding while the body stays upright. Takeoff requires the minimum airspeed, active wingbeat input, raised nose pitch, and positive net vertical force. Each successful takeoff consumes a re-arm latch; after landing, the wingbeat input must fall below its takeoff threshold for at least one grounded simulation step before another launch is allowed. Leaving and contacting the plane emit one-frame takeoff/landing events.
- The bundled pigeon has `idle_loop`, `flap_cycle`, `glide_loop`, `stall_loop`, `takeoff`, `landing`, and `ground_walk_loop` clips. Idle/glide/stall loop, flap follows the fixed-step phase, and takeoff/landing play once and hold their final poses.
- There is no dynamic stall, unsteady airflow, vortex wake, feather deformation, or phase-resolved aerodynamic wing-stroke simulation yet. The visible wing motion is a separate rigid-section debug animation.
- Starter parameters are tuning defaults, not measured species data. Each species needs a calibrated profile.
- The renderer can display scaled Lift, Drag, Thrust, and Weight vectors in the scene; press V to toggle them. These vectors are debug visualization, not a calibrated UI scale.
- The scalar implementation is the correctness reference. SIMD kernels have not been added yet; CPU feature detection already exists in `src/platform`.
- The model is connected to keyboard flight controls and a wireframe debug bird; a detailed imported model, skeletal/feather articulation, and phase-resolved wing forces remain future work.
- Jolt rigid-body/collision integration is still pending. The debug camera follows the bird's translation, but is not yet a full third-person gameplay camera.

## Validation

The aerodynamic test executable checks gravity, positive lift, drag direction, wind-relative airspeed, wingbeat thrust, fixed-step integration, control torque, stall detection, the complete takeoff/landing/re-arm cycle, and rejection of invalid input. The flight-sandbox tests cover input clamping, non-finite input rejection, simulation advancement, render-rate independence, state interpolation, and wingbeat-phase interpolation. The animation-state tests cover state priority, flap and airspeed hysteresis, ground-walk entry/exit hysteresis, stall recovery, non-finite inputs, and reset behavior. The debug-force tests cover vector geometry, color assignment, scale, and invalid input handling. CTest exposes these as `birdgame_aerodynamics_tests`, `birdgame_flight_sandbox_tests`, and `birdgame_flight_animation_state_tests`.

The `ground_walk_loop` swings the left and right legs in alternating phases while the body, head, and tail continue to move. Playback speed scales with signed forward ground speed using 1 m/s as the reference; reverse taxi plays the clip backwards, and the rate is capped at ±3×. The controller enters WALK above 0.18 m/s and returns to IDLE below 0.10 m/s to avoid rapid state changes near a single threshold. Each leg uses one rigid swing joint; articulated knees/ankles and terrain-aware foot placement remain future work. The next steps are calibrated species-specific parameter profiles, a numeric in-scene telemetry overlay, terrain-aware contact geometry, skeletal/feather articulation, phase-resolved wing forces, and repeatable takeoff/glide/turn/stall/recovery/landing scenarios.
