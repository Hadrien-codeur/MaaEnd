#include <chrono>
#include <cmath>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <vector>

#include "MapNavigator/navi_math.h"
#include "MapNavigator/zipline/zipline_ride_machine.h"

using namespace mapnavigator;

namespace
{

void Check(bool condition, const char* message)
{
    if (!condition) {
        throw std::runtime_error(message);
    }
}

// Only observations and input effects are simulated; all stage transitions use production code.
struct World final
{
    std::optional<NaviPosition> fix;
    int launches = 0;
    int dismounts = 0;
    int mount_checks = 0;
    int yaw_turns = 0;
    bool mounted = true;
    mutable int observe_count = 0;
    bool turn_available = true;

    ZiplineObservation Observe() const
    {
        // Advance virtual observation time past each settle window without sleeping or sending game input.
        return { .fix = fix,
                 .at = std::chrono::steady_clock::now()
                       + std::chrono::milliseconds(kZiplineLaunchSettleMs + 1 + observe_count++ * 40) };
    }

    MountVerdict CheckMounted()
    {
        ++mount_checks;
        return mounted ? MountVerdict::OnTower : MountVerdict::OnGround;
    }

    std::optional<double> TurnYaw(double delta)
    {
        if (!turn_available) {
            return std::nullopt;
        }
        ++yaw_turns;
        if (fix) {
            fix->angle = NormalizeHeading(fix->angle + delta);
        }
        return delta;
    }

    void FireLaunch() { ++launches; }

    void Dismount()
    {
        ++dismounts;
        mounted = false;
    }

    void Stand(const ZiplineNodeRef& node, double heading)
    {
        fix = NaviPosition { .x = node.x, .y = node.y, .angle = heading, .valid = true };
    }
};

World* g_world = nullptr;

} // namespace

namespace mapnavigator
{

struct ZiplineIo
{
};

ZiplineObservation ZiplineIoObserveTracked(ZiplineIo*, const std::vector<ZiplineNodeRef>&)
{
    return g_world->Observe();
}

ZiplineObservation ZiplineIoObserveGlobal(ZiplineIo*, const std::vector<ZiplineNodeRef>& hints)
{
    return ZiplineIoObserveTracked(nullptr, hints);
}

MountVerdict ZiplineIoCheckMounted(ZiplineIo*)
{
    return g_world->CheckMounted();
}

void ZiplineIoResetTracking(ZiplineIo*) {}

bool ZiplineIoResetPitchToMaximum(ZiplineIo*)
{
    return true;
}

std::optional<double> ZiplineIoTurnYaw(ZiplineIo*, double delta_deg)
{
    return g_world->TurnYaw(delta_deg);
}

bool ZiplineIoLowerPitchTo(ZiplineIo*, double)
{
    return true;
}

bool ZiplineIoPressMount(ZiplineIo*)
{
    return true;
}

void ZiplineIoFireLaunch(ZiplineIo*)
{
    g_world->FireLaunch();
}

void ZiplineIoDismount(ZiplineIo*)
{
    g_world->Dismount();
}

void ZiplineIoWait(ZiplineIo*, int32_t) {}

} // namespace mapnavigator

namespace
{

void Launch(ZiplineRide& ride, World& world, const ZiplineHopPlan& plan)
{
    g_world = &world;
    ZiplineIo io;
    const int launches_before = world.launches;
    world.Stand(plan.mount, CalcTargetRotation(plan.mount.x, plan.mount.y, plan.landing.x, plan.landing.y));
    BeginZiplineHop(&ride, plan, std::chrono::steady_clock::now());
    for (int tick = 0; tick < 12 && ride.stage != ZiplineStage::Fired; ++tick) {
        TickZiplineHop(&ride, &io);
    }
    Check(ride.stage == ZiplineStage::Fired && world.launches == launches_before + 1, "must launch toward the first hop");
    world.fix.reset();
    for (int tick = 0; tick < kZiplineRideLostFixes; ++tick) {
        TickZiplineHop(&ride, &io);
    }
    Check(ride.stage == ZiplineStage::Riding, "must confirm riding before relay");
}

HopCompleted Land(ZiplineRide& ride, World& world, const ZiplineNodeRef& endpoint, bool relay)
{
    g_world = &world;
    ZiplineIo io;
    if (relay) {
        SetZiplineRelayEndpoint(&ride, endpoint);
    }
    world.Stand(endpoint, 0.0);
    for (int tick = 0; tick < 60; ++tick) {
        const StageResult result = TickZiplineHop(&ride, &io);
        if (result.kind == StageResultKind::HopCompleted) {
            return result.hop_completed;
        }
        Check(result.kind != StageResultKind::ChainAbandoned, "landing must not abandon the chain");
    }
    throw std::runtime_error("landing did not complete");
}

void TestSegmentHandoff()
{
    const ZiplineNodeRef start { .x = 961.5, .y = 1830.75 };
    const ZiplineNodeRef first { .x = 941.25, .y = 1852.5 };
    const ZiplineNodeRef junction { .x = 530.25, .y = 1749.75 };
    const ZiplineNodeRef second { .x = 525.0, .y = 1699.5 };
    const ZiplineNodeRef finish { .x = 508.5, .y = 1652.25 };
    ZiplineRide ride;
    World world;
    const ZiplineHopPlan first_segment { .mount = start, .landing = first, .chain_continues = true, .relay_hops = 9 };
    Launch(ride, world, first_segment);
    const HopCompleted intermediate = Land(ride, world, junction, true);
    Check(intermediate.still_on_tower && world.dismounts == 0, "intermediate segment must stay on tower");
    Check(ZiplineTowerUnderfoot(ride) && SameTower(*ZiplineTowerUnderfoot(ride), junction), "underfoot must be the relay endpoint");
    Check(!SameTower(*ZiplineTowerUnderfoot(ride), first), "underfoot must not retain the first launch target");

    const int mount_checks_before = world.mount_checks;
    const ZiplineHopPlan final_segment {
        .mount = junction,
        .landing = second,
        .chain_continues = false,
        .exit_aim = ZiplineMountSpot { .x = 600.0, .y = 1652.25 },
        .relay_hops = 2,
        .dismount_heading = 101.0,
    };
    Launch(ride, world, final_segment);
    Check(world.mount_checks == mount_checks_before, "next segment must aim directly without remounting");
    const HopCompleted done = Land(ride, world, finish, true);
    Check(!done.still_on_tower && world.dismounts == 1, "only the final endpoint may dismount");
    Check(world.yaw_turns == 1 && std::abs(world.fix->angle - 101.0) < 0.01, "final dismount must honor authored heading");
    Check(!ZiplineTowerUnderfoot(ride), "no parked tower after final dismount");
    Check(ride.ledger.size() == 2 && world.launches == 2, "two segments must produce two launches and records");
}

void TestSingleHop(bool continues)
{
    ZiplineRide ride;
    World world;
    const ZiplineHopPlan plan { .mount = { .x = 100.0, .y = 100.0 }, .landing = { .x = 200.0, .y = 100.0 }, .chain_continues = continues };
    Launch(ride, world, plan);
    const HopCompleted done = Land(ride, world, plan.landing, false);
    Check(done.still_on_tower == continues, "ordinary hop continuation changed");
    Check(world.dismounts == (continues ? 0 : 1), "ordinary hop dismount changed");
    if (continues) {
        Check(ZiplineTowerUnderfoot(ride) && SameTower(*ZiplineTowerUnderfoot(ride), plan.landing), "ordinary intermediate tower changed");
    }
}

void TestDismountFailureUsesRelayEndpoint()
{
    const ZiplineNodeRef start { .level_id = "fixture", .world_x = 0, .world_z = 0, .has_world = true, .x = 100, .y = 100, .height = 280 };
    const ZiplineNodeRef end { .level_id = "fixture", .world_x = 1, .world_z = 1, .has_world = true, .x = 140, .y = 140, .height = 280 };
    ZiplineRide ride;
    World world;
    const ZiplineHopPlan plan { .mount = start, .landing = end, .exit_aim = ZiplineMountSpot { .x = 160, .y = 100 },
                                .relay_hops = 2, .dismount_heading = 45.0 };
    Launch(ride, world, plan);
    SetZiplineRelayEndpoint(&ride, end);
    world.Stand(end, 20.0);
    world.turn_available = false;
    ZiplineIo io;
    ride.parked_on = end;
    SetZiplineRelayEndpoint(&ride, end);
    const auto finish_at = std::chrono::steady_clock::now() + std::chrono::seconds(1);
    ride.landing.minimap_back_at = finish_at - std::chrono::seconds(1);
    ride.last_fix = *world.fix;
    for (int tick = 0; tick < 60; ++tick) {
        const StageResult result = TickZiplineHop(&ride, &io);
        if (result.kind == StageResultKind::ChainAbandoned) {
            Check(!world.dismounts && std::string_view(result.chain_abandoned.reason) == "zipline/dismount/heading_turn_rejected",
                  "failed dismount turn must abandon before dismounting");
            Check(ride.parked_on && SameTower(*ride.parked_on, end), "failed dismount must retain the actual relay endpoint");
            return;
        }
        Check(result.kind != StageResultKind::HopCompleted, "failed dismount must not report landed");
    }
    throw std::runtime_error("failed dismount turn was not reported");
}

} // namespace

int main()
{
    try {
        TestSegmentHandoff();
        TestSingleHop(true);
        TestSingleHop(false);
        TestDismountFailureUsesRelayEndpoint();
        std::cout << "Zipline segment handoff and single-hop regressions passed.\n";
        return 0;
    }
    catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
