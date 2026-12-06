#pragma once

namespace bg3::simulation
{
enum class FlightContactEvent : unsigned char
{
    none,
    takeoff,
    landing
};

// All values use SI units: metres, seconds, kilograms, newtons and radians.
struct Vec3
{
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
};

struct EulerAngles
{
    double pitch_rad = 0.0;
    double roll_rad = 0.0;
    double yaw_rad = 0.0;
};

struct FlightState
{
    Vec3 position_m{};
    Vec3 velocity_mps{};
    EulerAngles orientation{};
    // x = pitch rate, y = roll rate, z = yaw rate.
    Vec3 angular_velocity_rad_s{};
    bool grounded = false;
    // Prevents an automatic bounce after landing while wingbeat is held.
    // The pilot must release the wingbeat input on the ground before the next takeoff.
    bool takeoff_armed = true;
};

struct FlightControl
{
    // Average wingbeat command in [0, 1]. Later, articulated wing motion will
    // replace this averaged thrust approximation.
    double wingbeat = 0.0;
    double pitch = 0.0; // [-1, 1]
    double roll = 0.0;  // [-1, 1]
    double yaw = 0.0;   // [-1, 1]
    double ground_throttle = 0.0; // [-1, 1], forward/reverse ground motion
    double ground_steer = 0.0;   // [-1, 1], left/right ground steering
    double ground_pitch = 0.0;   // [-1, 1], nose-up/down on the ground
};

struct FlightEnvironment
{
    Vec3 wind_velocity_mps{};
    Vec3 gravity_mps2{0.0, 0.0, -9.80665};
    double air_density_kg_m3 = 1.225;
    // Optional infinite horizontal ground plane used by the flight sandbox.
    bool ground_plane_enabled = false;
    double ground_height_m = 0.0;
};

// Starter tuning values for a small bird. They are not claimed species
// measurements and must be calibrated against references.
struct FlightParameters
{
    double mass_kg = 0.35;
    double wing_area_m2 = 0.065;
    double frontal_area_m2 = 0.012;
    double aspect_ratio = 6.0;
    double oswald_efficiency = 0.80;
    double lift_slope_per_rad = 4.5;
    double max_lift_coefficient = 1.20;
    double stall_angle_rad = 0.28;
    double profile_drag_coefficient = 0.035;
    double parasite_drag_coefficient = 0.90;
    double max_wing_thrust_n = 2.8;

    Vec3 moment_of_inertia_kg_m2{0.012, 0.018, 0.020};
    Vec3 control_torque_nm{0.60, 0.90, 0.25};
    double angular_damping_nm_per_rad_s = 0.035;
    double ground_clearance_m = 0.25;
    double minimum_takeoff_speed_mps = 10.0;
    double minimum_takeoff_wingbeat = 0.1;
    double ground_roll_resistance_mps2 = 0.35;
    double ground_acceleration_mps2 = 3.0;
    double ground_braking_mps2 = 6.0;
    double ground_turn_rate_rad_s = 1.6;
    double ground_pitch_rate_rad_s = 0.9;
    double maximum_ground_pitch_rad = 0.28;
    double ground_lateral_friction_per_s = 8.0;
};

struct AeroTelemetry
{
    Vec3 total_force_n{};
    Vec3 lift_force_n{};
    Vec3 drag_force_n{};
    Vec3 thrust_force_n{};
    Vec3 weight_force_n{};
    double airspeed_mps = 0.0;
    double dynamic_pressure_pa = 0.0;
    double angle_of_attack_rad = 0.0;
    double lift_coefficient = 0.0;
    double drag_coefficient = 0.0;
    bool stalled = false;
};

// Calculates aerodynamic and gravity forces without mutating state.
// Returns false for invalid parameters or non-finite inputs.
bool evaluate_flight_forces(
    const FlightState& state,
    const FlightEnvironment& environment,
    const FlightParameters& parameters,
    const FlightControl& control,
    AeroTelemetry& telemetry) noexcept;

// Advances state with semi-implicit Euler integration. Use a fixed timestep
// (initial target: 1/120 s). Steps greater than 0.1 s are rejected.
bool step_flight(
    FlightState& state,
    const FlightEnvironment& environment,
    const FlightParameters& parameters,
    const FlightControl& control,
    double delta_time_s,
    AeroTelemetry* telemetry = nullptr) noexcept;
} // namespace bg3::simulation
