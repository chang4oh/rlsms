#include "Drone.h"

Drone::Drone(Vector3 startPos, float delay) :
    position(startPos), targetPosition(startPos), homePosition(startPos),
    selected(false), state(SwarmState::GROUNDED), takeoffDelay(delay), initialDelay(delay) {}

void Drone::Update(bool isSwarmActive, Vector3 groundOffset, float frameTime) {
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
            float targetY = homePosition.y + groundOffset.y + LIFT_HEIGHT;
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
            // Constantly track target position so typing updates instantly
            Vector3 dir = Vector3Subtract(targetPosition, position);
            float dist = Vector3Length(dir);

            if (dist > 0.01f) {
                dir = Vector3Normalize(dir);
                position = Vector3Add(position, Vector3Scale(dir, FLIGHT_SPEED * frameTime));

                // Prevent overshooting the target
                if (Vector3Length(Vector3Subtract(targetPosition, position)) > dist) {
                    position = targetPosition;
                }
            }
            break;
        }

        case SwarmState::RETURNING: {
            // Calculate coordinates strictly ABOVE the home pad
            Vector3 hoverTarget = {
                homePosition.x + groundOffset.x,
                homePosition.y + groundOffset.y + LIFT_HEIGHT,
                homePosition.z + groundOffset.z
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
            float groundY = homePosition.y + groundOffset.y;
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
void Drone::SetTargetPosition(Vector3 target) { targetPosition = target; }
void Drone::SetSelected(bool sel) { selected = sel; }

int Drone::GetCharID() const { return charID; }
void Drone::SetCharID(int charID) { this->charID = charID; }
