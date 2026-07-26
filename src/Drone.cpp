#include "Drone.h"

Drone::Drone(Vector3 startPos) : position(startPos), targetPosition(startPos), homePosition(startPos), selected(false) {}

void Drone::Update(float speedFlight, float speedLanding, float speedLiftoff, bool isSwarmActive, Vector3 groundOffset, float radius, float frameTime) {
    float currentSpeed = speedFlight;
    float distToGround = position.y - groundOffset.y - radius;

    if (!isSwarmActive && distToGround < 10.0f) {
        currentSpeed = speedLanding;
    } else if (isSwarmActive && distToGround < 5.0f) {
        currentSpeed = speedLiftoff;
    }

    float frameSpeed = currentSpeed * frameTime;

    position.x = Lerp(position.x, targetPosition.x, frameSpeed);
    position.y = Lerp(position.y, targetPosition.y, frameSpeed);
    position.z = Lerp(position.z, targetPosition.z, frameSpeed);
}

Vector3 Drone::GetPosition() const { return position; }
Vector3 Drone::GetTargetPosition() const { return targetPosition; }
Vector3 Drone::GetHomePosition() const { return homePosition; }
bool Drone::IsSelected() const { return selected; }

void Drone::SetPosition(Vector3 pos) { position = pos; }
void Drone::SetTargetPosition(Vector3 target) { targetPosition = target; }
void Drone::SetSelected(bool sel) { selected = sel; }