#pragma once
#include "raylib.h"
#include "raymath.h"

#include <cstddef>
#include <vector>

enum class SwarmState {
    GROUNDED,
    WAITING_TO_LIFT,
    LIFTING,
    FLYING,
    // The return sequence starts in row-sized batches so F5 looks and flies
    // like the existing staggered liftoff rather than collapsing at once.
    WAITING_TO_LAND,
    RETURNING,       // New state: Fly horizontally to position above home pad
    HOVERING_CANVAS,
    LANDING
};

class Drone {
private:
    int charID = -1;
    int characterSlotId = -1;
    Color displayColor = WHITE;
    bool displayCell = false;
    bool displayVisible = false;

    Vector3 position;
    Vector3 targetPosition;
    Vector3 homePosition;
    bool selected;

    SwarmState state;
    float takeoffDelay; // Staggered timer
    float initialDelay;      // Remember the stagger for future liftoffs
    float landingDelay;
    // Retain momentum while a physical ticker column changes target. This
    // produces a continuous turn instead of a stop-and-go redraw each tick.
    Vector3 flightVelocity{0.0f, 0.0f, 0.0f};
    // A seated display column follows a continuously moving target between
    // logical ticker admissions. This is its planned velocity, in world
    // space; queue ingress still follows discrete safety waypoints.
    Vector3 continuousTargetVelocity{0.0f, 0.0f, 0.0f};
    bool hasContinuousTargetVelocity = false;

    std::vector<Vector3> flightWaypoints;
    std::size_t nextWaypoint = 0;

    static constexpr float LIFT_SPEED = 5.0f;
    static constexpr float FLIGHT_SPEED = 8.0f;
    static constexpr float LAND_SPEED = 3.0f;
    static constexpr float LIFT_HEIGHT = 5.0f;
    static constexpr float FLIGHT_ACCELERATION = 32.0f;

public:
    Drone(Vector3 startPos, float delay = 0.0f);

    void Update(bool isSwarmActive, float frameTime);

    void TriggerTakeoff();
    void TriggerLanding();

    // Getters and Setters
    Vector3 GetPosition() const;
    Vector3 GetTargetPosition() const;
    Vector3 GetHomePosition() const;
    bool IsSelected() const;
    SwarmState GetState() const;

    void SetPosition(Vector3 pos);
    void SetTargetPosition(Vector3 target);
    // Follow a target that itself moves at a known, steady velocity. Used by
    // the physical ticker so drones scroll linearly instead of stopping at
    // each native CSV column boundary.
    void SetContinuousTargetPosition(Vector3 target, Vector3 velocity);
    // The short staging point is normally just behind the display plane.
    // Unlike the old index-scaled altitude lanes, it never sends a drone far
    // above the character area before a ticker update.
    void SetFlightPath(Vector3 finalTarget, Vector3 stagingPoint);
    // Updates only the final leg of an active queue ingress. Its same-row
    // staging leg remains intact when the display scrolls underneath it.
    void SetFlightFinalTarget(Vector3 target);
    void SetSelected(bool sel);

    void SetCharID(int id);
    int GetCharID() const;
    void SetCharacterSlotId(int id);
    int GetCharacterSlotId() const;
    void SetDisplayColor(Color color);
    Color GetDisplayColor() const;
    void SetDisplayCell(bool value);
    bool IsDisplayCell() const;
    void SetDisplayVisible(bool value);
    bool IsDisplayVisible() const;
    bool IsFlightPlanComplete(float threshold = 0.2f) const;
    bool HasCompletedFlightIngress() const;
    float GetMaximumPlannedHeight() const;

    static constexpr float GetMaximumSpeed() { return FLIGHT_SPEED; }
    static constexpr float GetMinimumTakeoffHeight() { return LIFT_HEIGHT; }
};
