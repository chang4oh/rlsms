#pragma once
#include "raylib.h"
#include "raymath.h"

enum class SwarmState {
    GROUNDED,
    WAITING_TO_LIFT,
    LIFTING,
    FLYING,
    RETURNING,       // New state: Fly horizontally to position above home pad
    HOVERING_CANVAS,
    LANDING
};

class Drone {
private:
    int charID = -1;

    Vector3 position;
    Vector3 targetPosition;
    Vector3 homePosition;
    bool selected;

    SwarmState state;
    float takeoffDelay; // Staggered timer
    float initialDelay; // Remember the stagger for future liftoffs

    const float LIFT_SPEED = 5.0f;
    const float FLIGHT_SPEED = 8.0f;
    const float LAND_SPEED = 3.0f;
    const float LIFT_HEIGHT = 5.0f;

public:
    Color displayColor;

    // --- KINEMATIC TRACKING VARIABLES ---
    Vector3 prevPosition = {0, 0, 0};
    Vector3 currentVelocity = {0, 0, 0};
    Vector3 currentAcceleration = {0, 0, 0};
    float currentSpeed = 0.0f;
    float currentAccelMag = 0.0f;
    bool exceedsLimits = false;
    // ------------------------------------

    Drone(Vector3 startPos, float delay = 0.0f);

    void Update(bool isSwarmActive, float frameTime);

    void TriggerTakeoff();
    void TriggerLanding();

    // Getters and Setters
    Vector3 GetPosition() const;
    Vector3 GetTargetPosition() const;
    Vector3 GetHomePosition() const;
    bool IsSelected() const;

    void SetPosition(Vector3 pos);
    void SetTargetPosition(Vector3 target);
    void SetSelected(bool sel);

    void SetCharID(int id);
    int GetCharID() const;
};