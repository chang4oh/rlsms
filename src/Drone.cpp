#include "Drone.h"

#include <algorithm>
#include <cmath>

namespace {

constexpr float kTargetEpsilon = 0.01f;
constexpr float kContinuousFollowGain = 7.0f;

Vector3 LimitVectorLength(const Vector3 value, const float maximumLength) {
    const float length = Vector3Length(value);
    if (length <= maximumLength || length <= 0.0f) {
        return value;
    }
    return Vector3Scale(value, maximumLength / length);
}

} // namespace

Drone::Drone(Vector3 startPos, float delay) :
    position(startPos), targetPosition(startPos), homePosition(startPos),
    selected(false), state(SwarmState::GROUNDED), takeoffDelay(delay), initialDelay(delay),
    landingDelay(delay) {}

void Drone::Update(const bool isSwarmActive, const float frameTime) {
    // Keep this fallback in addition to ToggleSwarmActive(). It makes a
    // Drone safe to exercise independently and protects the swarm if a
    // global state change happens between target assignment and an update.
    if (isSwarmActive && state == SwarmState::GROUNDED) {
        TriggerTakeoff();
    } else if (isSwarmActive &&
               (state == SwarmState::WAITING_TO_LAND ||
                state == SwarmState::RETURNING ||
                state == SwarmState::LANDING)) {
        // Cancelling a landing should never drag a drone across the ground.
        // Drones already low lift vertically first; the remainder simply
        // continue their current display target from their safe altitude.
        flightVelocity = {0.0f, 0.0f, 0.0f};
        landingDelay = initialDelay;
        state = position.y < homePosition.y + LIFT_HEIGHT * 0.95f
                    ? SwarmState::LIFTING
                    : SwarmState::FLYING;
    } else if (!isSwarmActive) {
        if (state == SwarmState::WAITING_TO_LIFT) {
            // The drone never left the pad, so F5 simply cancels its launch.
            state = SwarmState::GROUNDED;
            takeoffDelay = initialDelay;
        } else if (state == SwarmState::FLYING || state == SwarmState::LIFTING) {
            TriggerLanding();
        }
    }

    switch (state) {
        case SwarmState::WAITING_TO_LIFT:
            takeoffDelay -= frameTime;
            if (takeoffDelay <= 0.0f) {
                takeoffDelay = 0.0f;
                state = SwarmState::LIFTING;
            }
            break;

        case SwarmState::LIFTING: {
            const float targetY = homePosition.y + LIFT_HEIGHT;
            position.y += LIFT_SPEED * frameTime;
            if (position.y >= targetY) {
                position.y = targetY;
                flightVelocity = {0.0f, 0.0f, 0.0f};
                state = SwarmState::FLYING;
            }
            break;
        }

        case SwarmState::FLYING: {
            // Consume more than one reached waypoint in one frame. The old
            // code snapped, stopped and waited a whole render frame at every
            // staging leg, which made an otherwise straight ticker path look
            // like it was shaking.
            float remainingTime = std::max(0.0f, frameTime);
            for (int leg = 0; leg < 8 && remainingTime > 0.0f; ++leg) {
                const bool followingWaypoint = nextWaypoint < flightWaypoints.size();
                const Vector3 destination = followingWaypoint
                                                ? flightWaypoints[nextWaypoint]
                                                : targetPosition;
                Vector3 toDestination = Vector3Subtract(destination, position);
                const float distance = Vector3Length(toDestination);
                if (distance <= kTargetEpsilon && followingWaypoint) {
                    position = destination;
                    ++nextWaypoint;
                    continue;
                }
                if (distance <= kTargetEpsilon && !hasContinuousTargetVelocity) {
                    position = destination;
                    flightVelocity = {0.0f, 0.0f, 0.0f};
                    break;
                }

                const Vector3 direction = distance > kTargetEpsilon
                                              ? Vector3Scale(toDestination, 1.0f / distance)
                                              : Vector3{0.0f, 0.0f, 0.0f};
                Vector3 desiredVelocity{};
                if (!followingWaypoint && hasContinuousTargetVelocity) {
                    // Follow the moving display target at its commanded
                    // speed, with a bounded positional correction to remove
                    // any tiny frame-rate drift without a stop/restart.
                    desiredVelocity = LimitVectorLength(
                        Vector3Add(
                            continuousTargetVelocity,
                            Vector3Scale(toDestination, kContinuousFollowGain)),
                        FLIGHT_SPEED);
                } else {
                    const float desiredSpeed = std::min(
                        FLIGHT_SPEED,
                        std::sqrt(2.0f * FLIGHT_ACCELERATION * distance));
                    desiredVelocity = Vector3Scale(direction, desiredSpeed);
                }

                const Vector3 velocityDelta = Vector3Subtract(desiredVelocity, flightVelocity);
                const float deltaLength = Vector3Length(velocityDelta);
                const float maximumDelta = FLIGHT_ACCELERATION * remainingTime;
                if (deltaLength > maximumDelta && deltaLength > 0.0f) {
                    flightVelocity = Vector3Add(
                        flightVelocity,
                        Vector3Scale(velocityDelta, maximumDelta / deltaLength));
                } else {
                    flightVelocity = desiredVelocity;
                }

                if (followingWaypoint || !hasContinuousTargetVelocity) {
                    // Do not retain a component that would take a safety
                    // path farther away from its next fixed waypoint.
                    const float forwardVelocity = Vector3DotProduct(flightVelocity, direction);
                    if (forwardVelocity < 0.0f) {
                        flightVelocity = Vector3Subtract(
                            flightVelocity,
                            Vector3Scale(direction, forwardVelocity));
                    }
                }

                const Vector3 movement = Vector3Scale(flightVelocity, remainingTime);
                const float movementTowardDestination = Vector3DotProduct(movement, direction);
                if ((followingWaypoint || !hasContinuousTargetVelocity) &&
                    movementTowardDestination >= distance) {
                    const float speedTowardDestination =
                        std::max(kTargetEpsilon, Vector3DotProduct(flightVelocity, direction));
                    position = destination;
                    if (!followingWaypoint) {
                        flightVelocity = {0.0f, 0.0f, 0.0f};
                        break;
                    }
                    ++nextWaypoint;
                    remainingTime = std::max(
                        0.0f,
                        remainingTime - distance / speedTowardDestination);
                    continue;
                }

                position = Vector3Add(position, movement);
                break;
            }
            break;
        }

        case SwarmState::WAITING_TO_LAND:
            // Stay motionless at the current safe flight position until this
            // ground-grid row's scheduled landing batch starts.
            landingDelay -= frameTime;
            if (landingDelay <= 0.0f) {
                landingDelay = 0.0f;
                flightVelocity = {0.0f, 0.0f, 0.0f};
                state = SwarmState::RETURNING;
            }
            break;

        case SwarmState::RETURNING: {
            // First align above the home pad; only then descend vertically.
            const Vector3 hoverTarget{
                homePosition.x,
                homePosition.y + LIFT_HEIGHT,
                homePosition.z,
            };
            Vector3 direction = Vector3Subtract(hoverTarget, position);
            const float distance = Vector3Length(direction);
            if (distance > 0.05f) {
                direction = Vector3Normalize(direction);
                const float step = std::min(FLIGHT_SPEED * frameTime, distance);
                position = Vector3Add(position, Vector3Scale(direction, step));
                if (step >= distance) {
                    position = hoverTarget;
                }
            } else {
                position = hoverTarget;
                flightVelocity = {0.0f, 0.0f, 0.0f};
                state = SwarmState::LANDING;
            }
            break;
        }

        case SwarmState::LANDING: {
            position.y -= LAND_SPEED * frameTime;
            if (position.y <= homePosition.y) {
                position.y = homePosition.y;
                state = SwarmState::GROUNDED;
                takeoffDelay = initialDelay;
                landingDelay = initialDelay;
                flightVelocity = {0.0f, 0.0f, 0.0f};
            }
            break;
        }

        case SwarmState::GROUNDED:
        case SwarmState::HOVERING_CANVAS:
            break;
    }
}

void Drone::TriggerTakeoff() {
    if (state != SwarmState::GROUNDED) {
        return;
    }
    takeoffDelay = initialDelay;
    landingDelay = initialDelay;
    flightVelocity = {0.0f, 0.0f, 0.0f};
    state = SwarmState::WAITING_TO_LIFT;
}

void Drone::TriggerLanding() {
    if (state == SwarmState::WAITING_TO_LIFT) {
        state = SwarmState::GROUNDED;
        takeoffDelay = initialDelay;
        return;
    }
    if (state != SwarmState::FLYING && state != SwarmState::LIFTING) {
        return;
    }
    landingDelay = initialDelay;
    flightVelocity = {0.0f, 0.0f, 0.0f};
    state = SwarmState::WAITING_TO_LAND;
}

Vector3 Drone::GetPosition() const { return position; }
Vector3 Drone::GetTargetPosition() const { return targetPosition; }
Vector3 Drone::GetHomePosition() const { return homePosition; }
bool Drone::IsSelected() const { return selected; }
SwarmState Drone::GetState() const { return state; }

void Drone::SetPosition(const Vector3 pos) {
    position = pos;
    flightVelocity = {0.0f, 0.0f, 0.0f};
    continuousTargetVelocity = {0.0f, 0.0f, 0.0f};
    hasContinuousTargetVelocity = false;
}

void Drone::SetTargetPosition(const Vector3 target) {
    // Frame assignment is intentionally frequent. Reapplying a direct target
    // must leave a drone's in-progress interpolation intact.
    if (flightWaypoints.empty() && !hasContinuousTargetVelocity &&
        Vector3Distance(targetPosition, target) < kTargetEpsilon) {
        return;
    }
    targetPosition = target;
    flightWaypoints.clear();
    nextWaypoint = 0;
    continuousTargetVelocity = {0.0f, 0.0f, 0.0f};
    hasContinuousTargetVelocity = false;
}

void Drone::SetContinuousTargetPosition(const Vector3 target, const Vector3 velocity) {
    // This is intentionally a direct target: only seated columns use it.
    // Queue ingress uses SetFlightFinalTarget instead so its safety legs are
    // never erased by the next render frame.
    if (nextWaypoint < flightWaypoints.size()) {
        SetFlightFinalTarget(target);
        return;
    }
    // Completed ingress paths leave their historical waypoints in the vector.
    // They are no longer active, so discard them before enabling the moving
    // target; otherwise a formed character would never enter continuous mode.
    flightWaypoints.clear();
    nextWaypoint = 0;
    targetPosition = target;
    continuousTargetVelocity = velocity;
    hasContinuousTargetVelocity = true;
}

void Drone::SetFlightPath(const Vector3 finalTarget, const Vector3 stagingPoint) {
    // Reassigning an unchanged staged display frame must not restart a drone
    // that is already moving into its permanent pixel cell.
    if (Vector3Distance(targetPosition, finalTarget) < kTargetEpsilon &&
        (nextWaypoint < flightWaypoints.size() ||
         Vector3Distance(position, finalTarget) < kTargetEpsilon)) {
        return;
    }

    targetPosition = finalTarget;
    continuousTargetVelocity = {0.0f, 0.0f, 0.0f};
    hasContinuousTargetVelocity = false;
    flightWaypoints.clear();
    nextWaypoint = 0;

    // The waiting queue is a set of straight row lines. Its front drone is
    // already directly behind the matching right-edge pixel, so one uniform
    // shallow staging point is sufficient and avoids invented rear corridors.
    if (Vector3Distance(position, stagingPoint) > kTargetEpsilon) {
        flightWaypoints.push_back(stagingPoint);
    }
    if (flightWaypoints.empty() ||
        Vector3Distance(flightWaypoints.back(), finalTarget) > kTargetEpsilon) {
        flightWaypoints.push_back(finalTarget);
    }
}

void Drone::SetFlightFinalTarget(const Vector3 target) {
    targetPosition = target;
    if (!flightWaypoints.empty()) {
        // The final item remains the only continuously updated element; the
        // rear transit and display staging points keep their safe geometry.
        flightWaypoints.back() = target;
    }
}

void Drone::SetSelected(const bool sel) { selected = sel; }

int Drone::GetCharID() const { return charID; }
void Drone::SetCharID(const int value) { charID = value; }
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

bool Drone::HasCompletedFlightIngress() const {
    return state == SwarmState::FLYING && nextWaypoint >= flightWaypoints.size();
}

float Drone::GetMaximumPlannedHeight() const {
    float maximum = std::max(position.y, targetPosition.y);
    for (std::size_t index = nextWaypoint; index < flightWaypoints.size(); ++index) {
        maximum = std::max(maximum, flightWaypoints[index].y);
    }
    return maximum;
}
