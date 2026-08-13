#include "Drone.h"

#include <cmath>
#include <iostream>

namespace {

int failures = 0;

void Check(const bool condition, const char* expression, const int line) {
    if (!condition) {
        std::cerr << "CHECK failed on line " << line << ": " << expression << '\n';
        ++failures;
    }
}

#define CHECK(expression) Check((expression), #expression, __LINE__)

void AdvanceToFlight(Drone& drone) {
    for (int step = 0; step < 24; ++step) {
        drone.Update(true, 0.1f);
    }
}

void TestF5LandingUsesGroundRowBatches() {
    Drone firstRow({0.0f, 0.0f, 0.0f}, 0.0f);
    Drone nextRow({3.0f, 0.0f, 0.0f}, 0.35f);
    firstRow.SetTargetPosition({0.0f, 5.0f, 0.0f});
    nextRow.SetTargetPosition({3.0f, 5.0f, 0.0f});

    AdvanceToFlight(firstRow);
    AdvanceToFlight(nextRow);
    CHECK(firstRow.GetState() == SwarmState::FLYING);
    CHECK(nextRow.GetState() == SwarmState::FLYING);

    // The zero-delay row begins returning immediately, while the next row
    // waits at its current airborne position for the same stagger used by
    // liftoff.
    firstRow.Update(false, 0.01f);
    nextRow.Update(false, 0.01f);
    CHECK(firstRow.GetState() == SwarmState::RETURNING);
    CHECK(nextRow.GetState() == SwarmState::WAITING_TO_LAND);

    nextRow.Update(false, 0.20f);
    CHECK(nextRow.GetState() == SwarmState::WAITING_TO_LAND);
    nextRow.Update(false, 0.20f);
    CHECK(nextRow.GetState() == SwarmState::RETURNING);

    // Pressing F5 again during the delayed landing resumes safe flight
    // without forcing a grounded horizontal move.
    nextRow.Update(true, 0.01f);
    CHECK(nextRow.GetState() == SwarmState::FLYING);
}

void TestQueueIngressUsesOneSameRowStagingLeg() {
    Drone drone({0.0f, 0.0f, -3.0f}, 0.0f);
    AdvanceToFlight(drone);
    CHECK(drone.GetState() == SwarmState::FLYING);
    // Keep the test focused on the short queue-to-display route rather than
    // the independent lift-to-canvas climb.
    drone.SetPosition({0.0f, 5.0f, -3.0f});

    // A row head is directly behind its matching right-edge pixel. It enters
    // through one uniform staging point, without a slot-specific rear detour.
    drone.SetFlightPath(
        {0.0f, 5.0f, 0.0f},
        {0.0f, 5.0f, -1.5f});
    // A fractional ticker update changes only the final display point; the
    // staging leg remains intact.
    drone.SetFlightFinalTarget({-0.3f, 5.0f, 0.0f});
    drone.Update(true, 0.05f);

    const Vector3 position = drone.GetPosition();
    CHECK(std::fabs(position.x) < 0.01f);
    CHECK(position.z > -3.0f);

    // The renderer uses completed ingress rather than an exact distance to a
    // target that keeps scrolling left every frame. Once the drone reaches
    // its display cell, that readiness remains true throughout continuous
    // ticker motion.
    for (int step = 0; step < 20 && !drone.HasCompletedFlightIngress(); ++step) {
        drone.Update(true, 0.05f);
    }
    CHECK(drone.HasCompletedFlightIngress());
    drone.SetContinuousTargetPosition({-0.6f, 5.0f, 0.0f}, {-3.0f, 0.0f, 0.0f});
    drone.Update(true, 0.05f);
    CHECK(drone.HasCompletedFlightIngress());
}

void TestContinuousTickerTargetMovesWithoutCellBoundaryPause() {
    Drone drone({0.0f, 0.0f, 0.0f}, 0.0f);
    AdvanceToFlight(drone);
    CHECK(drone.GetState() == SwarmState::FLYING);

    // The target starts under the drone but has a planned leftward velocity.
    // A ticker cell must begin moving in this same frame rather than wait for
    // a later whole-column target change.
    drone.SetContinuousTargetPosition({0.0f, 5.0f, 0.0f}, {-6.0f, 0.0f, 0.0f});
    drone.Update(true, 0.05f);
    const float firstX = drone.GetPosition().x;
    CHECK(firstX < 0.0f);

    drone.SetContinuousTargetPosition({-0.30f, 5.0f, 0.0f}, {-6.0f, 0.0f, 0.0f});
    drone.Update(true, 0.05f);
    CHECK(drone.GetPosition().x < firstX);
}

} // namespace

int main() {
    TestF5LandingUsesGroundRowBatches();
    TestQueueIngressUsesOneSameRowStagingLeg();
    TestContinuousTickerTargetMovesWithoutCellBoundaryPause();
    if (failures != 0) {
        std::cerr << failures << " drone motion test(s) failed\n";
        return 1;
    }
    std::cout << "Drone motion tests passed\n";
    return 0;
}
