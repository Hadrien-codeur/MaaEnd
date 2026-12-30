#include "zipline_action.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <optional>
#include <string>
#include <vector>

#include <MaaFramework/MaaAPI.h>
#include <MaaUtils/Logger.h>
#include <meojson/json.hpp>

#include "../../utils.h"
#include "../Backend/backend.h"
#include "../control/camera_pitch.h"
#include "../control/motion_controller.h"
#include "../navi_config.h"
#include "../navi_log.h"
#include "../navi_time.h"
#include "../process_state.h"
#include "../semantic/heading_turn.h"
#include "../semantic/semantic_helpers.h"
#include "../sensing/maa_task.h"
#include "../sensing/position_provider.h"
#include "../sensing/task_stop.h"
#include "../state_machine/navigation_state_machine.h"
#include "zipline_ride_machine.h"

namespace mapnavigator
{

namespace
{

struct NodeRunResult
{
    bool succeeded = false;
    bool hit = false;
};

// 跑一个 pipeline 节点, 分开回答子任务是否正常结束和点名节点是否命中。未命中时兜底出口仍可让
// 子任务成功; 只有「表里有且 completed」才表示提示确实在屏幕上、动作也确实发了出去。
NodeRunResult run_node_and_report_hit(MaaContext* context, const char* entry, const char* node, const std::string& pipeline_override)
{
    MaaTasker* tasker = MaaContextGetTasker(context);
    if (tasker == nullptr) {
        return {};
    }
    const MaaTaskId task_id = MaaContextRunTask(context, entry, pipeline_override.c_str());
    if (task_id == MaaInvalidId) {
        LogWarn << "Zipline subtask failed to dispatch." << VAR(entry);
        return {};
    }

    ScopedStringBuffer entry_name;
    MaaSize node_count = 0;
    MaaStatus status = MaaStatus_Invalid;
    if (entry_name.Get() == nullptr) {
        return {};
    }
    // MaaContextRunTask dispatches an asynchronous subtask. Reading its detail in the
    // same tick races the task startup and can report zero nodes even when the mount
    // prompt is visibly present. Wait for the task to reach a terminal state before
    // inspecting the named recognition node.
    constexpr int kSubtaskPollLimit = 200;
    for (int poll = 0; poll < kSubtaskPollLimit; ++poll) {
        if (!MaaTaskerGetTaskDetail(tasker, task_id, entry_name.Get(), nullptr, &node_count, &status)) {
            return {};
        }
        if (status != MaaStatus_Pending && status != MaaStatus_Running) {
            break;
        }
        SleepFor(10);
    }
    if (status == MaaStatus_Pending || status == MaaStatus_Running || node_count == 0) {
        LogWarn << "Zipline subtask did not reach a terminal state." << VAR(entry) << VAR(status) << VAR(node_count);
        return {};
    }
    std::vector<MaaNodeId> node_ids(node_count);
    if (!MaaTaskerGetTaskDetail(tasker, task_id, entry_name.Get(), node_ids.data(), &node_count, &status)) {
        return {};
    }

    NodeRunResult result { .succeeded = status == MaaStatus_Succeeded };
    for (const MaaNodeId node_id : node_ids) {
        ScopedStringBuffer node_name;
        MaaRecoId reco_id = 0;
        MaaActId action_id = 0;
        MaaBool completed = 0;
        if (node_name.Get() == nullptr || !MaaTaskerGetNodeDetail(tasker, node_id, node_name.Get(), &reco_id, &action_id, &completed)) {
            return {};
        }
        const char* raw = MaaStringBufferGet(node_name.Get());
        if (raw != nullptr && std::strcmp(raw, node) == 0) {
            result.hit = completed != 0;
            return result;
        }
    }
    return result;
}

std::string build_mount_override()
{
    json::object exit_node;
    exit_node["next"] = json::array {};
    json::object root;
    root[kZiplineMountExitNode] = std::move(exit_node);
    return json::value(std::move(root)).dumps();
}

bool press_mount_prompt(MaaContext* context)
{
    return run_node_and_report_hit(context, kZiplineMountEntryNode, kZiplineMountRecognitionNode, build_mount_override()).hit;
}

std::string build_pitch_reset_override(int units)
{
    json::object param;
    param["dx"] = 0;
    param["dy"] = units;
    json::object reset_node;
    reset_node["custom_action_param"] = std::move(param);
    json::object root;
    root[kZiplinePitchResetNode] = std::move(reset_node);
    return json::value(std::move(root)).dumps();
}

std::vector<maplocator::SearchHint> landing_hints(Navigator* nav, const std::vector<ZiplineNodeRef>& hint_nodes)
{
    std::vector<maplocator::SearchHint> hints;
    const std::string zone = nav->position->zone_id;
    if (!zone.empty()) {
        for (const ZiplineNodeRef& node : hint_nodes) {
            hints.push_back(maplocator::SearchHint { .zone_id = zone, .x = node.x, .y = node.y, .radius = kZiplineLandingHintRadiusWu });
        }
    }
    return hints;
}

} // namespace

struct ZiplineIo
{
    Navigator* nav;
};

ZiplineObservation ZiplineIoObserveTracked(ZiplineIo* io, const std::vector<ZiplineNodeRef>& hint_nodes)
{
    ZiplineObservation obs;
    obs.at = std::chrono::steady_clock::now();
    const std::vector<maplocator::SearchHint> hints = landing_hints(io->nav, hint_nodes);
    const bool captured = CaptureTracked(CapturePartsOf(*io->nav), io->nav->position, {}, hints);
    if (captured) {
        obs.fix = *io->nav->position;
    }
    return obs;
}

ZiplineObservation ZiplineIoObserveGlobal(ZiplineIo* io, const std::vector<ZiplineNodeRef>& hint_nodes)
{
    ZiplineObservation obs;
    obs.at = std::chrono::steady_clock::now();
    const std::vector<maplocator::SearchHint> hints = landing_hints(io->nav, hint_nodes);
    const bool captured = CaptureGlobal(CapturePartsOf(*io->nav), io->nav->position, {}, hints);
    if (captured) {
        obs.fix = *io->nav->position;
    }
    return obs;
}

// 右上角按钮上架后会收起, 所以命中地面判据即在地面, 否则再看底部引导
MountVerdict ZiplineIoCheckMounted(ZiplineIo* io)
{
    if (io->nav->maa_context == nullptr) {
        return MountVerdict::Unclear;
    }
    if (run_node_and_report_hit(io->nav->maa_context, kZiplineOnGroundEntryNode, kZiplineOnGroundNode, "{}").hit) {
        return MountVerdict::OnGround;
    }
    const bool hint = run_node_and_report_hit(io->nav->maa_context, kZiplineOnTowerHintEntryNode, kZiplineOnTowerHintNode, "{}").hit;
    return hint ? MountVerdict::OnTower : MountVerdict::Unclear;
}

void ZiplineIoResetTracking(ZiplineIo* io)
{
    ResetSensorTracking(io->nav->position_provider);
}

// 俯仰无读数, 只能拉到天空方向的硬限位当已知位置; 走 pipeline 节点是因为 Swipe 会带一次左键
bool ZiplineIoResetPitchToMaximum(ZiplineIo* io)
{
    const int units = static_cast<int>(
        std::lround(-kZiplinePitchResetRangeScale * PitchRangeUnits(*io->nav->input_backend, io->nav->process->sensitivity)));
    if (UsesTouchBackend(*io->nav->input_backend)) {
        if (units == 0) {
            return false;
        }
        return SendViewDeltaSync(io->nav->input_backend, 0, units);
    }
    if (io->nav->maa_context == nullptr) {
        LogWarn << "Zipline aim: no pipeline context to reset the pitch.";
        return false;
    }
    bool completed = false;
    if (units != 0) {
        completed = run_node_and_report_hit(
            io->nav->maa_context,
            kZiplinePitchResetNode,
            kZiplinePitchResetNode,
            build_pitch_reset_override(units))
            .hit;
    }
    if (!completed) {
        LogWarn << "Zipline aim: the pitch reset task did not complete." << VAR(kZiplinePitchResetNode) << VAR(units);
        return false;
    }
    return true;
}

std::optional<double> ZiplineIoTurnYaw(ZiplineIo* io, double delta_deg)
{
    const double cap = SteeringProfileOf(*io->nav->input_backend).max_batch_delta_deg;
    const double step = std::clamp(delta_deg, -cap, cap);
    if (!semantic_nodes::TurnToHeadingOnce(io->nav, step)) {
        return std::nullopt;
    }
    return step;
}

bool ZiplineIoLowerPitchTo(ZiplineIo* io, double elevation_deg)
{
    const double fraction = CameraVerticalFractionForElevation(elevation_deg);
    const int units = static_cast<int>(std::lround(fraction * PitchRangeUnits(*io->nav->input_backend, io->nav->process->sensitivity)));
    if (units == 0) {
        return true;
    }
    return SendViewDeltaSync(io->nav->input_backend, 0, units);
}

bool ZiplineIoPressMount(ZiplineIo* io)
{
    return press_mount_prompt(io->nav->maa_context);
}

void ZiplineIoFireLaunch(ZiplineIo* io)
{
    HoldPosition(io->nav->motion_controller);
    TriggerZiplineLaunchSync(io->nav->input_backend);
}

void ZiplineIoDismount(ZiplineIo* io)
{
    TriggerZiplineDismountSync(io->nav->input_backend, kZiplineDismountHoldMs);
}

void ZiplineIoWait(ZiplineIo*, int32_t ms)
{
    SleepFor(ms);
}

namespace semantic_nodes
{

namespace
{

size_t skip_continuous_run(const std::vector<Waypoint>& path, size_t index)
{
    while (index < path.size() && IsContinuousRun(path[index])) {
        ++index;
    }
    return index;
}

// 整条链一起丢, 留一跳重规划就会把人送回刚失败的索
size_t drop_zipline_chain(Navigator* nav, const char* reason)
{
    const std::vector<Waypoint>& path = nav->session->current_path;
    const size_t hop = skip_continuous_run(path, nav->session->current_node_idx);
    size_t dropped = 0;
    while (hop + dropped < path.size() && path[hop + dropped].zipline_hop) {
        ++dropped;
    }
    if (dropped != 0) {
        NoteInteraction(nav->session);
        LeaveWaypointsThrough(nav->session, hop + dropped - 1, reason);
    }
    return dropped;
}

Result restart_after_dropped_chain(Navigator* nav, const char* reason)
{
    Result result;
    nav->runtime_state.zipline_approach = {};
    ResetOnWaypointAdvance(&nav->runtime_state);
    RestartRouteTracking(&nav->runtime_state.route);
    ResetSensorTracking(nav->position_provider);
    ResetProgress(nav->session);
    // ResetOnWaypointAdvance 会清掉恢复状态和重规划标志, 这两行必须在它后面
    BeginZiplineRecovery(&nav->runtime_state.zipline_recovery, std::chrono::steady_clock::now());
    RequestDynamicReplan(&nav->runtime_state);

    SelectPhaseOrFinishRoute(nav, reason);
    result.consumed = true;
    result.stay_in_current_tick = true;
    return result;
}

Result abandon_chain_from_ground(Navigator* nav, const char* reason, const char* detail)
{
    HoldAndArmCameraAlign(nav);
    LeaveZiplineTower(nav);
    const size_t dropped = drop_zipline_chain(nav, reason);
    LogWarn << "Action: ZIPLINE given up, recovering from a fresh position." << VAR(reason) << VAR(detail) << VAR(dropped)
            << VAR_AS(stay_on_tower, false) << VAR(nav->position->x) << VAR(nav->position->y);
    return restart_after_dropped_chain(nav, reason);
}

Result abandon_chain_on_tower(Navigator* nav, const char* reason, const char* detail)
{
    HoldAndArmCameraAlign(nav);
    const size_t dropped = drop_zipline_chain(nav, reason);
    NoteStandingTower(nav->session, ZiplineTowerUnderfoot(nav->runtime_state.zipline_ride));
    LogWarn << "Action: ZIPLINE given up, recovering from a fresh position." << VAR(reason) << VAR(detail) << VAR(dropped)
            << VAR_AS(stay_on_tower, true) << VAR(nav->position->x) << VAR(nav->position->y);
    return restart_after_dropped_chain(nav, reason);
}

bool current_hop_starts_underfoot(Navigator* nav)
{
    const std::optional<ZiplineNodeRef> tower = ZiplineTowerUnderfoot(nav->runtime_state.zipline_ride);
    if (!tower || !HasCurrentWaypoint(*nav->session)) {
        return false;
    }
    const Waypoint& waypoint = CurrentWaypoint(*nav->session);
    return waypoint.zipline_hop && SameTower(waypoint.zipline_hop->mount, *tower);
}

Result finish_hop(Navigator* nav, const HopCompleted& done)
{
    Result result;
    result.consumed = true;
    result.stay_in_current_tick = true;

    const size_t relay_end_index = nav->runtime_state.zipline_relay_end_index;
    if (nav->runtime_state.zipline_relay.required > 0 && !nav->runtime_state.zipline_relay.readyForLanding()) {
        return AbandonZipline(nav, "zipline_relay_landed_early", "continuous relay landed before its input budget completed");
    }
    if (nav->runtime_state.zipline_relay.required > 0 && relay_end_index >= nav->session->current_node_idx) {
        NoteInteraction(nav->session);
        LeaveWaypointsThrough(nav->session, relay_end_index, "zipline_relay_endpoint_confirmed");
    }
    else {
        NoteCanonicalFinalGoalConsumed(nav->session, CurrentAbsoluteNodeIndex(*nav->session), done.at, "zipline_ride_complete");
        NoteInteraction(nav->session);
        LeaveCurrentWaypoint(nav->session, ActionType::INTERACT, "zipline_ride_complete");
    }
    // 最终离索段不能覆盖尚未执行的固定滑索, 即使阶段机意外提前下索也必须停止。
    const std::vector<Waypoint>& remaining_path = nav->session->current_path;
    const bool fixed_hops_remaining =
        !nav->runtime_state.fixed_zipline_route.empty()
        && std::any_of(
            remaining_path.begin() + static_cast<std::ptrdiff_t>(nav->session->current_node_idx),
            remaining_path.end(),
            [](const Waypoint& waypoint) { return waypoint.zipline_hop.has_value(); });
    if (fixed_hops_remaining && (!done.still_on_tower || !current_hop_starts_underfoot(nav))) {
        return AbandonZipline(nav, "fixed_zipline_segment_handoff_failed", "remaining fixed hops do not start on the confirmed tower");
    }
    const bool needs_fixed_departure_rejoin =
        nav->runtime_state.has_fixed_departure_path && !done.still_on_tower && !fixed_hops_remaining;
    nav->runtime_state.zipline_relay = {};
    nav->runtime_state.zipline_relay_end_index = 0;
    ResetOnWaypointAdvance(&nav->runtime_state);
    LogInfo << "Action: ZIPLINE ride landed." << VAR(done.at.x) << VAR(done.at.y) << VAR(done.still_on_tower);
    if (!done.at.zone_id.empty()) {
        UpdateCurrentZone(nav->session, done.at.zone_id);
    }
    ResetProgress(nav->session);
    ResetNavigationAssistState(&nav->runtime_state);
    RestartRouteTracking(&nav->runtime_state.route);
    // 起步确认直接置位, 下一跳的上索点就在脚下, 拦住就得先走开再走回来
    ConfirmStartupAt(&nav->runtime_state.route, done.at);
    ResetSensorTracking(nav->position_provider);

    // ResetNavigationAssistState above clears recovery bookkeeping. Re-arm the deferred fixed departure
    // handoff afterwards so the next navigation tick expands from the measured landing, not the nominal tower.
    if (needs_fixed_departure_rejoin && HasCurrentWaypoint(*nav->session)) {
        nav->runtime_state.fixed_departure_rejoin_requested = true;
        BeginZiplineRecovery(&nav->runtime_state.zipline_recovery, std::chrono::steady_clock::now());
        RequestDynamicReplan(&nav->runtime_state);
        LogInfo << "Fixed zipline landed; rejoining departure path from measured position." << VAR(done.at.x) << VAR(done.at.y)
                << VAR(nav->session->current_node_idx);
    }

    if (!HasCurrentWaypoint(*nav->session)) {
        LeaveZiplineTower(nav);
        ConcludeRouteTail(nav->session, done.at, "route_tail_consumed");
        return result;
    }
    if (done.still_on_tower) {
        if (SkipToHopUnderfoot(nav, "zipline_ride_complete")) {
            return StartZiplineHop(nav, CurrentWaypoint(*nav->session), 0.0);
        }
        LeaveZiplineTower(nav);
    }
    RequestDynamicReplan(&nav->runtime_state);
    SelectPhaseOrFinishRoute(nav, "zipline_ride_complete");
    return result;
}

} // namespace

// 面板只给离身位最近的设备, 原地重按还是同一个答案, 所以换下一个站位
Result AdvanceMountSpot(Navigator* nav, const Waypoint& waypoint, const char* reason)
{
    constexpr const char* kGiveUpReason = "zipline_prompt_missing";
    constexpr const char* kGiveUpDetail = "no mount prompt from any stand point at this tower";
    if (!waypoint.zipline_hop) {
        return AbandonZipline(nav, kGiveUpReason, kGiveUpDetail);
    }
    const ZiplineHopPlan& plan = *waypoint.zipline_hop;
    ZiplineApproachState& approach = nav->runtime_state.zipline_approach;
    const size_t spot_count = plan.mount_spots.size();
    FollowMountTower(&approach, plan.mount);
    const size_t cursor = approach.spot_index;
    if (cursor + 1 >= spot_count) {
        MarkZiplineMountUnreachable(&nav->runtime_state.zipline_ride, plan);
        return AbandonZipline(nav, kGiveUpReason, kGiveUpDetail);
    }

    approach.spot_index = cursor + 1;
    approach.press_missed = true;
    const ZiplineMountSpot& spot = plan.mount_spots[approach.spot_index];
    const bool retargeted = RetargetCurrentWaypoint(nav->session, spot.x, spot.y, reason);
    if (retargeted) {
        // 旧坐标上攒的最好距离会让无进展判据误以为人在倒退
        ResetProgress(nav->session);
    }
    // 硬时钟不归零的话, 下一拍就会把剩下的站位一口气烧光
    ResetHardProgress(nav->session);
    LogWarn << "Action: ZIPLINE no mount prompt here; walking to the next stand point." << VAR(reason) << VAR(retargeted)
            << VAR(approach.spot_index) << VAR(spot_count) << VAR(spot.x) << VAR(spot.y);
    RestartRouteTracking(&nav->runtime_state.route);
    ConfirmStartupAt(&nav->runtime_state.route, *nav->position);
    ResetSensorTracking(nav->position_provider);
    SelectPhaseOrFinishRoute(nav, reason);

    Result result;
    result.consumed = true;
    result.stay_in_current_tick = true;
    return result;
}

bool SkipToHopUnderfoot(Navigator* nav, const char* reason)
{
    const std::optional<ZiplineNodeRef> underfoot = ZiplineTowerUnderfoot(nav->runtime_state.zipline_ride);
    if (!underfoot) {
        return false;
    }
    const std::vector<Waypoint>& path = nav->session->current_path;
    const size_t current = nav->session->current_node_idx;
    const size_t hop = skip_continuous_run(path, current);
    if (hop >= path.size() || !path[hop].zipline_hop || !SameTower(path[hop].zipline_hop->mount, *underfoot)) {
        return false;
    }
    if (hop > current) {
        LogInfo << "Next hop leaves from the tower underfoot; skipping the walk to its stand point." << VAR(reason) << VAR(current)
                << VAR(hop) << VAR(underfoot->x) << VAR(underfoot->y);
        NoteInteraction(nav->session);
        LeaveWaypointsThrough(nav->session, hop - 1, reason);
    }
    return true;
}

Result AbandonZipline(Navigator* nav, const char* reason, const char* detail)
{
    if (!nav->runtime_state.fixed_zipline_route.empty()) {
        HoldAndArmCameraAlign(nav);
        const ZiplineRelayCounter& relay = nav->runtime_state.zipline_relay;
        const auto fail_and_log = [&](const ZiplineStage stage, const ZiplineNodeRef& origin,
                                      const std::optional<ZiplineNodeRef>& parked_on) {
            LogError << "Fixed zipline route failed; stopping without fallback." << VAR(nav->runtime_state.fixed_zipline_route)
                     << VAR(reason) << VAR(detail) << VAR(nav->session->current_node_idx) << VAR_AS(stage, StageName(stage))
                     << VAR(parked_on.has_value()) << VAR(origin.has_world) << VAR(origin.x) << VAR(origin.y) << VAR(origin.height)
                     << VAR(relay.pressed) << VAR(relay.required) << VAR(relay.awaiting_clear)
                     << VAR(nav->runtime_state.zipline_relay_endpoint.has_value())
                     << VAR(nav->session->current_path.size())
                     << VAR(nav->position->valid) << VAR(nav->position->angle) << VAR(nav->position->zone_id);
        };
        const ZiplineRide& ride = nav->runtime_state.zipline_ride;
        const auto under = ZiplineTowerUnderfoot(ride);
        fail_and_log(ride.stage, under.value_or(ride.origin), under ? ride.parked_on : std::nullopt);
        Result result;
        result.request_failure = true;
        result.failure_reason = reason;
        result.failure_log_message = detail;
        return result;
    }
    return abandon_chain_from_ground(nav, reason, detail);
}

bool ScreenShowsZiplineTower(Navigator* nav)
{
    ZiplineIo io { nav };
    return ZiplineIoCheckMounted(&io) == MountVerdict::OnTower;
}

void StepOffZiplineTower(Navigator* nav)
{
    ZiplineIo io { nav };
    ZiplineIoDismount(&io);
    // 刚下来的那几百毫秒移动指令还会被架子吃掉
    SleepFor(kZiplineLaunchSettleMs);
}

void LeaveZiplineTower(Navigator* nav)
{
    ZiplineRide* ride = &nav->runtime_state.zipline_ride;
    if (ZiplineOnTower(*ride)) {
        StepOffZiplineTower(nav);
    }
    RecordDismissedHop(ride);
    ResetZiplineHop(ride);
}

Result StartZiplineHop(Navigator* nav, const Waypoint& waypoint, double actual_distance)
{
    Result result;
    HoldAndArmCameraAlign(nav);

    if (!waypoint.zipline_hop) {
        return AbandonZipline(nav, "zipline_hop_missing", "waypoint carries no hop plan");
    }

    // 站在别的架子上瞄, 发出去的是那根架子的索, 还会把好索记成坏的
    ZiplineRide* ride = &nav->runtime_state.zipline_ride;
    const std::optional<ZiplineNodeRef> underfoot = ZiplineTowerUnderfoot(*ride);
    if (underfoot && !SameTower(waypoint.zipline_hop->mount, *underfoot)) {
        LogWarn << "Standing on a tower this hop does not start from; stepping down first." << VAR(underfoot->x) << VAR(underfoot->y)
                << VAR(waypoint.zipline_hop->mount.x) << VAR(waypoint.zipline_hop->mount.y);
        LeaveZiplineTower(nav);
    }

    if (!ZiplineOnTower(*ride)) {
        if (nav->maa_context == nullptr) {
            return AbandonZipline(nav, "zipline_no_context", "no pipeline context to recognize the mount prompt");
        }
        if (!press_mount_prompt(nav->maa_context)) {
            // 预筛提前叫停时认不出, 说明那个图标不属于滑索架, 接着走
            if (nav->runtime_state.semantic.zipline_prompt_probe) {
                LogInfo << "Zipline mount pre-filter did not hold up; keeping the approach." << VAR(actual_distance);
                return result;
            }
            LogInfo << "No mount prompt at this stand point; moving on to the next one." << VAR(actual_distance);
            return AdvanceMountSpot(nav, waypoint, "zipline_mount_no_prompt");
        }
        nav->runtime_state.zipline_approach.press_missed = false;
    }

    ZiplineHopPlan plan = *waypoint.zipline_hop;
    if (plan.relay_hops > 0) {
        const std::vector<Waypoint>& path = nav->session->current_path;
        const size_t start_index = nav->session->current_node_idx;
        if (start_index >= path.size() || plan.relay_hops > path.size() - start_index) {
            return AbandonZipline(nav, "zipline_relay_invalid", "continuous segment exceeds the fixed route");
        }
        const size_t end_index = start_index + plan.relay_hops - 1;
        for (size_t index = start_index; index <= end_index; ++index) {
            if (path[index].action != ActionType::INTERACT || !path[index].zipline_hop) {
                return AbandonZipline(nav, "zipline_relay_invalid", "continuous segment crosses a non-zipline waypoint");
            }
        }
        const ZiplineHopPlan& segment_tail = *path[end_index].zipline_hop;
        nav->runtime_state.zipline_relay_endpoint = segment_tail.landing;
        // 首发仍瞄第一跳；落架后的续跳与下索语义属于本段末跳。
        plan.chain_continues = segment_tail.chain_continues;
        plan.dismount_heading = segment_tail.dismount_heading;
        plan.exit_aim = segment_tail.exit_aim;
        nav->runtime_state.zipline_relay = { .required = plan.relay_hops - 1 };
        nav->runtime_state.zipline_relay_end_index = end_index;
        LogInfo << "ZIPLINE relay configured; waiting for launch confirmation." << VAR(plan.relay_hops)
                << VAR(nav->runtime_state.zipline_relay.required) << VAR(end_index) << VAR(plan.landing.x) << VAR(plan.landing.y)
                << VAR(nav->runtime_state.zipline_relay_endpoint->x) << VAR(nav->runtime_state.zipline_relay_endpoint->y);
    }
    else {
        nav->runtime_state.zipline_relay = {};
        nav->runtime_state.zipline_relay_endpoint.reset();
        nav->runtime_state.zipline_relay_end_index = 0;
    }
    const auto hop_started_at = std::chrono::steady_clock::now();
    if (!ZiplineHopResumable(*ride, *waypoint.zipline_hop)) {
        CloseOpenHop(ride, hop_started_at);
    }
    BeginZiplineHop(ride, plan, hop_started_at);
    LogInfo << "Action: ZIPLINE hop started." << VAR(plan.landing.x) << VAR(plan.landing.y)
            << VAR(nav->runtime_state.zipline_relay_endpoint ? nav->runtime_state.zipline_relay_endpoint->x : 0.0)
            << VAR(nav->runtime_state.zipline_relay_endpoint ? nav->runtime_state.zipline_relay_endpoint->y : 0.0)
            << VAR(plan.planned_elevation_deg) << VAR(plan.chain_continues) << VAR(actual_distance);
    // 航点等落地再推进, 起滑时人还在上索点, 链尾也不能在这里收工
    UpdatePhase(nav->session, NaviPhase::WaitZipline, "zipline_hop_started");
    result.consumed = true;
    result.stay_in_current_tick = true;
    return result;
}

Result TickZiplineRide(Navigator* nav)
{
    Result result;
    HoldPosition(nav->motion_controller);

    ZiplineRide* ride = &nav->runtime_state.zipline_ride;
    if (ride->stage == ZiplineStage::Idle) {
        return AbandonZipline(nav, "zipline_ride_idle", "waiting on a ride that is not running");
    }
    auto& relay = nav->runtime_state.zipline_relay;
    if (ZiplineRelayShouldPoll(ride->stage, relay)) {
        MaaTasker* tasker = nav->maa_context == nullptr ? nullptr : MaaContextGetTasker(nav->maa_context);
        if (tasker == nullptr || TaskStopping(nav->maa_context)) {
            return AbandonZipline(nav, "zipline_relay_cancelled", "continuous relay cancelled before another input");
        }
        const auto now = std::chrono::steady_clock::now();
        if (relay.progress_at.time_since_epoch().count() == 0) {
            relay.progress_at = now;
            LogInfo << "ZIPLINE relay monitoring started after launch confirmation." << VAR(relay.pressed) << VAR(relay.required);
        }
        const int64_t elapsed_ms = std::chrono::duration_cast<std::chrono::milliseconds>(now - relay.progress_at).count();
        if (ZiplineRelayProgressTimedOut(elapsed_ms)) {
            LogError << "ZIPLINE relay prompt timeout." << VAR(relay.pressed) << VAR(relay.required) << VAR(relay.awaiting_clear)
                     << VAR(elapsed_ms);
            return AbandonZipline(nav, "zipline_relay_prompt_timeout", "next relay prompt or its disappearance was not observed");
        }
        const bool press = relay.canPress();
        const bool was_waiting_clear = relay.awaiting_clear;
        const NodeRunResult probe = run_node_and_report_hit(
            nav->maa_context,
            press ? "MapNavigatorZiplineRelayPressStart" : "MapNavigatorZiplineRelayObserveStart",
            press ? "MapNavigatorZiplineRelayPress" : "MapNavigatorZiplineRelayObserve",
            "{}");
        if (TaskStopping(nav->maa_context)) {
            return AbandonZipline(nav, "zipline_relay_cancelled", "continuous relay cancelled during prompt recognition");
        }
        if (!probe.succeeded) {
            return AbandonZipline(nav, "zipline_relay_pipeline_failed", "relay recognition or key action failed");
        }
        if (press && probe.hit) {
            relay.commitPress();
            relay.progress_at = std::chrono::steady_clock::now();
            LogInfo << "ZIPLINE relay E pressed; waiting for prompt disappearance." << VAR(relay.pressed) << VAR(relay.required);
        }
        else {
            relay.observe(probe.hit);
            if (was_waiting_clear && !probe.hit) {
                relay.progress_at = std::chrono::steady_clock::now();
                LogInfo << "ZIPLINE relay prompt consumed." << VAR(relay.pressed) << VAR(relay.required);
            }
        }
        if (relay.readyForLanding()) {
            if (!nav->runtime_state.zipline_relay_endpoint) {
                return AbandonZipline(nav, "zipline_relay_endpoint_missing", "continuous relay has no endpoint for landing classification");
            }
            SetZiplineRelayEndpoint(ride, *nav->runtime_state.zipline_relay_endpoint);
            nav->runtime_state.zipline_relay_endpoint.reset();
            ResetSensorTracking(nav->position_provider);
            LogInfo << "ZIPLINE relay input complete; checking only the segment endpoint." << VAR(relay.pressed);
        }
        SleepFor(kZiplineRideRetryIntervalMs);
        result.stay_in_current_tick = true;
        return result;
    }
    ZiplineIo io { nav };
    const StageResult outcome = TickZiplineHop(ride, &io);

    if (outcome.kind == StageResultKind::HopCompleted) {
        return finish_hop(nav, outcome.hop_completed);
    }
    if (outcome.kind == StageResultKind::ChainAbandoned) {
        return AbandonZipline(nav, outcome.chain_abandoned.reason, "the ride machine gave this chain up");
    }
    if (outcome.kind == StageResultKind::ReplanRequested) {
        if (!nav->runtime_state.fixed_zipline_route.empty()) {
            return AbandonZipline(nav, "fixed_zipline_replan_forbidden", "fixed route cannot replace a failed hop");
        }
        if (outcome.replan_requested.still_on_tower) {
            return abandon_chain_on_tower(nav, "zipline_replan_requested", "waiting on the tower for a new route");
        }
        return abandon_chain_from_ground(nav, "zipline_replan_requested", "this hop is dead, re-routing from the ground");
    }
    if (outcome.kind == StageResultKind::NeedsReposition) {
        return AdvanceMountSpot(nav, CurrentWaypoint(*nav->session), "zipline_mount_unmounted");
    }
    result.stay_in_current_tick = true;
    SleepFor(kZiplineRideRetryIntervalMs);
    return result;
}

} // namespace semantic_nodes

} // namespace mapnavigator
