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

Pitch, roll, and yaw inputs apply configurable control torques against simple angular damping. Linear movement uses semi-implicit Euler integration. The `FixedStepClock` in `src/simulation/fixed_step_clock.*` accumulates variable frame time and calls a simulation callback at a fixed frequency; 120 Hz is the initial target. It caps catch-up work to avoid a spiral of death, reports discarded time, and exposes an interpolation alpha for rendering. The application loop is not connected to this clock yet. Individual flight steps over 0.1 seconds are rejected.

## Current limitations

- Wingbeat is currently an average thrust control, not a time-resolved wing-stroke simulation.
- There is no dynamic stall, unsteady airflow, vortex wake, feather deformation, or articulated wing simulation yet.
- Starter parameters are tuning defaults, not measured species data. Each species needs a calibrated profile.
- The scalar implementation is the correctness reference. SIMD kernels have not been added yet; CPU feature detection already exists in `src/platform`.
- The fixed-step accumulator has not yet been connected to the interactive application loop.
- The model is not yet connected to a player controller, Jolt body, camera, or rendered bird in the Vulkan window.

## Validation

The aerodynamic test executable checks gravity, positive lift, drag direction, wind-relative airspeed, wingbeat thrust, fixed-step integration, control torque, stall detection, and rejection of invalid input. CTest exposes these checks as `birdgame_aerodynamics_tests`.

The next steps are application-loop integration, species-specific parameter profiles, force debug visualization, and a simple controllable flight sandbox.
