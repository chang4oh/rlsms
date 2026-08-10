#include "Drone.h"

#include <algorithm>
#include <cmath>

Drone::Drone(Vector3 startPos, float delay) :
    position(startPos), targetPosition(startPos), homePosition(startPos),
    selected(false), state(SwarmState::GROUNDED), takeoffDelay(delay), initialDelay(delay) {}



void Drone::Update(bool isSwarmActive, float frameTime) {
    // 1. Check for global state changes (F5 toggle)
    if (isSwarmActive && state == SwarmState::GROUNDED) {
        state = SwarmState::WAITING_TO_LIFT;
    }
    else if (!isSwarmActive) {
        if (state == SwarmState::WAITING_TO_LIFT) {
            // Never actually left the ground — just cancel the pending liftoff
            state = SwarmState::GROUNDED;
            takeoffDelay = initialDelay;
        }
        else if (state == SwarmState::FLYING || state == SwarmState::LIFTING) {
            state = SwarmState::RETURNING;
        }
    }

    // 2. Execute current state
    switch (state) {
        case SwarmState::WAITING_TO_LIFT:
            takeoffDelay -= frameTime;
            if (takeoffDelay <= 0.0f) state = SwarmState::LIFTING;
            break;

        case SwarmState::LIFTING: {
            // Move strictly up (+Y)
            float targetY = homePosition.y + LIFT_HEIGHT;
            position.y += LIFT_SPEED * frameTime;

            if (position.y >= targetY) {
                position.y = targetY; // Lock height
                state = SwarmState::FLYING;
            }
            break;
        }

        /*the drone will go to the targetPosition
         *position is the current position
         *targetPosition is the place to move
         *direction is the difference, normalized, multiplied by speed and current time
         *set position to targetPosition stabalize position
         */
        case SwarmState::FLYING: {
            // A display slot provides a staged path (lift -> lane -> final
            // pixel). Direct targets still work for the legacy/ground path.
            const Vector3 destination = nextWaypoint < flightWaypoints.size()
                                            ? flightWaypoints[nextWaypoint]
                                            : targetPosition;
            Vector3 dir = Vector3Subtract(destination, position);
            float dist = Vector3Length(dir);

            if (dist > 0.01f) {
                dir = Vector3Normalize(dir);
                const float step = FLIGHT_SPEED * frameTime;
                if (step >= dist) {
                    position = destination;
                    if (nextWaypoint < flightWaypoints.size()) {
                        ++nextWaypoint;
                    }
                } else {
                    position = Vector3Add(position, Vector3Scale(dir, step));
                }
            } else if (nextWaypoint < flightWaypoints.size()) {
                position = destination;
                ++nextWaypoint;
            }
            break;
        }

        case SwarmState::RETURNING: {
            // Calculate coordinates strictly ABOVE the home pad
            Vector3 hoverTarget = {
                homePosition.x,
                homePosition.y + LIFT_HEIGHT,
                homePosition.z
            };

            Vector3 dir = Vector3Subtract(hoverTarget, position);
            float dist = Vector3Length(dir);

            if (dist > 0.05f) {
                // Fly at flight speed back to hover position
                dir = Vector3Normalize(dir);
                position = Vector3Add(position, Vector3Scale(dir, FLIGHT_SPEED * frameTime));

                if (Vector3Length(Vector3Subtract(hoverTarget, position)) > dist) {
                    position = hoverTarget;
                }
            } else {
                position = hoverTarget;
                state = SwarmState::LANDING; // Aligned above pad, safe to drop
            }
            break;
        }

        case SwarmState::LANDING: {
            // Move strictly down (-Y)
            float groundY = homePosition.y;
            position.y -= LAND_SPEED * frameTime;

            if (position.y <= groundY) {
                position.y = groundY;
                state = SwarmState::GROUNDED;
                takeoffDelay = initialDelay; // Reset stagger delay for the next F5 launch
            }
            break;
        }
    }
}
Vector3 Drone::GetPosition() const { return position; }
Vector3 Drone::GetTargetPosition() const { return targetPosition; }
Vector3 Drone::GetHomePosition() const { return homePosition; }
bool Drone::IsSelected() const { return selected; }

void Drone::SetPosition(Vector3 pos) { position = pos; }
void Drone::SetTargetPosition(Vector3 target) {
    targetPosition = target;
    flightWaypoints.clear();
    nextWaypoint = 0;
}

void Drone::SetFlightPath(const Vector3 finalTarget, const Vector3 stagingPoint) {
    // Reassigning an unchanged staged display frame must not restart a drone
    // that is already moving into its permanent pixel cell.
    if (Vector3Distance(targetPosition, finalTarget) < 0.01f &&
        (nextWaypoint < flightWaypoints.size() || Vector3Distance(position, finalTarget) < 0.01f)) {
        return;
    }

    targetPosition = finalTarget;
    flightWaypoints.clear();
    nextWaypoint = 0;

    // The staging point is a shallow point behind the target display cell.
    // It avoids the former one-altitude-band-per-drone path, which could send
    // late-index drones tens of metres above the display before every tick.
    if (Vector3Distance(position, stagingPoint) > 0.01f) {
        flightWaypoints.push_back(stagingPoint);
    }
    if (Vector3Distance(stagingPoint, finalTarget) > 0.01f) {
        flightWaypoints.push_back(finalTarget);
    }
}
void Drone::SetSelected(bool sel) { selected = sel; }

int Drone::GetCharID() const { return charID; }
void Drone::SetCharID(int charID) { this->charID = charID; }
void Drone::SetCharacterSlotId(const int id) { characterSlotId = id; }
int Drone::GetCharacterSlotId() const { return characterSlotId; }
void Drone::SetDisplayColor(const Color color) { displayColor = color; }
Color Drone::GetDisplayColor() const { return displayColor; }
void Drone::SetDisplayCell(const bool value) { displayCell = value; }
bool Drone::IsDisplayCell() const { return displayCell; }
void Drone::SetDisplayVisible(const bool value) { displayVisible = value; }
bool Drone::IsDisplayVisible() const { return displayVisible; }
bool Drone::IsFlightPlanComplete(const float threshold) const {
    return state == SwarmState::FLYING && nextWaypoint >= flightWaypoints.size() &&
           Vector3Distance(position, targetPosition) <= threshold;
}

float Drone::GetMaximumPlannedHeight() const {
    float maximum = std::max(position.y, targetPosition.y);
    for (std::size_t index = nextWaypoint; index < flightWaypoints.size(); ++index) {
        maximum = std::max(maximum, flightWaypoints[index].y);
    }
    return maximum;
}
