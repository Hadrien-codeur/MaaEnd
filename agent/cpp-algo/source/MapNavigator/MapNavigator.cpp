#include "MapNavigator.h"

#include <cstring>

#include <MaaUtils/Logger.h>

#include "navi_config.h"
#include "navi_controller.h"
#include "navi_param_parser.h"
#include "process_state.h"
#include "sensing/pipeline_node_reader.h"
#include "zipline/zipline_leg_planner.h"
#include "zipline/zipline_preference.h"

namespace mapnavigator
{

namespace
{

constexpr MaaBool kMaaTrue = 1;
constexpr MaaBool kMaaFalse = 0;

// 跨导航、跨 tasker 共用, 只此一份
NavProcessState g_process_state;

} // namespace

MaaBool MAA_CALL MapNavigateActionRun(
    MaaContext* context,
    [[maybe_unused]] MaaTaskId task_id,
    [[maybe_unused]] const char* node_name,
    [[maybe_unused]] const char* custom_action_name,
    const char* custom_action_param,
    [[maybe_unused]] MaaRecoId reco_id,
    [[maybe_unused]] const MaaRect* box,
    [[maybe_unused]] void* trans_arg)
{
    if (custom_action_param == nullptr || std::strlen(custom_action_param) == 0) {
        return kMaaTrue;
    }

    LogInfo << "MapNavigateActionRun param string: " << custom_action_param;

    NaviParam param;
    if (!TryParseNaviParam(&param, custom_action_param)) {
        return kMaaFalse;
    }
    LogInfo << "Navigation parameters parsed." << VAR(param.path.size()) << VAR(param.fixed_approach_path.size())
            << VAR(param.fixed_departure_path.size());

    if (param.path.empty()) {
        return kMaaTrue;
    }

    ResolveInteractTextNodes(&param, context);
    LogInfo << "Navigation interaction text resolved; reading zipline preference.";
    // 读不出就留空, 本次不用升降索
    TryReadNodeInteractTexts(context, kRopeInteractTextNode, &param.rope_interact_text);
    if (!TryReadNodeInteractTexts(context, kBoatCallTextNode, &param.boat_call_text)) {
        param.boat_enabled = false;
    }
    if (!TryReadNodeInteractTexts(context, kLifterCallTextNode, &param.lifter_call_text)) {
        param.lifter_enabled = false;
    }
    ZiplineOutcome* zipline_outcome = ThreadZiplineOutcome();
    *zipline_outcome = {};
    param.zipline_enabled = ResolveZiplineEnabled(context, param.zipline_enabled);
    LogInfo << "Navigation zipline preference resolved." << VAR(param.zipline_enabled);
    if (param.zipline_enabled) {
        LogInfo << "Navigation reading zipline account identity.";
        param.zipline_account_id = ReadOrCaptureZiplineAccountId(context);
        LogInfo << "Navigation zipline account resolution completed.";
        if (!param.zipline_account_id.empty()) {
            ClaimLegacyZiplineRecords(param.zipline_account_id);
        }
    }

    // 规划在 navmesh 基础层上进行, 实时定位要先换算到基础像素坐标
    param.normalize_position_via_navmesh = true;

    LogInfo << "Navigation entering controller.";
    const bool arrived = RunNavigation(&g_process_state, zipline_outcome, context, param);
    NoticeZiplineOutcome(&g_process_state.zipline_notices, context, *zipline_outcome);
    return arrived ? kMaaTrue : kMaaFalse;
}

} // namespace mapnavigator
