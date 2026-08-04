#include "Drone.h"

Drone::Drone(Vector3 startPos, float delay) :
    position(startPos), targetPosition(startPos), homePosition(startPos),
    selected(false), state(SwarmState::GROUNDED), takeoffDelay(delay), initialDelay(delay),
    displayColor(WHITE) {}

void Drone::Update(bool isSwarmActive, float frameTime) {
    // 1. Check for global state changes (F5 toggle)
    if (isSwarmActive && state == SwarmState::GROUNDED) {
        state = SwarmState::WAITING_TO_LIFT;
    }
    else if (!isSwarmActive) {
        if (state == SwarmState::WAITING_TO_LIFT) {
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
            float targetY = homePosition.y + LIFT_HEIGHT;
            position.y += LIFT_SPEED * frameTime;

            if (position.y >= targetY) {
                position.y = targetY; // Lock height
                state = SwarmState::FLYING;
            }
            break;
        }

        case SwarmState::FLYING: {
            Vector3 dir = Vector3Subtract(targetPosition, position);
            float dist = Vector3Length(dir);

            if (dist > 0.01f) {
                dir = Vector3Normalize(dir);
                position = Vector3Add(position, Vector3Scale(dir, FLIGHT_SPEED * frameTime));

                if (Vector3Length(Vector3Subtract(targetPosition, position)) > dist) {
                    position = targetPosition;
                }
            }
            break;
        }

        case SwarmState::RETURNING: {
            Vector3 hoverTarget = {
                homePosition.x,
                homePosition.y + LIFT_HEIGHT,
                homePosition.z
            };

            Vector3 dir = Vector3Subtract(hoverTarget, position);
            float dist = Vector3Length(dir);

            if (dist > 0.05f) {
                dir = Vector3Normalize(dir);
                position = Vector3Add(position, Vector3Scale(dir, FLIGHT_SPEED * frameTime));

                if (Vector3Length(Vector3Subtract(hoverTarget, position)) > dist) {
                    position = hoverTarget;
                }
            } else {
                position = hoverTarget;
                state = SwarmState::LANDING;
            }
            break;
        }

        case SwarmState::LANDING: {
            float groundY = homePosition.y;
            position.y -= LAND_SPEED * frameTime;

            if (position.y <= groundY) {
                position.y = groundY;
                state = SwarmState::GROUNDED;
                takeoffDelay = initialDelay;
            }
            break;
        }
    }

    // 3. Kinematic Tracking
    if (frameTime > 0.0f) {
        Vector3 newVelocity = Vector3{
            (position.x - prevPosition.x) / frameTime,
            (position.y - prevPosition.y) / frameTime,
            (position.z - prevPosition.z) / frameTime
        };

        currentAcceleration = Vector3{
            (newVelocity.x - currentVelocity.x) / frameTime,
            (newVelocity.y - currentVelocity.y) / frameTime,
            (newVelocity.z - currentVelocity.z) / frameTime
        };

        currentVelocity = newVelocity;
        prevPosition = position;

        currentSpeed = Vector3Length(currentVelocity);
        currentAccelMag = Vector3Length(currentAcceleration);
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