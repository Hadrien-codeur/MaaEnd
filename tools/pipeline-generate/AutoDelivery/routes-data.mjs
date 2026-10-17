import {depots, destinations, rawJson} from "./model.mjs";

function buildFixedPath(path) {
    return path.map((point) => {
        if (Array.isArray(point) || point.required !== true) {
            return point;
        }
        // 固定路线终点由已验证的离索步行段与业务交付节点负责。
        if (point.action === "INTERACT") {
            return {action: "RUN", target: point.target};
        }
        const {required, ...movement} = point;
        return movement;
    });
}

// 普通节点保留上游策略；固定路线是独立的显式许可，不改变 walk_only 的普通分流。
export function buildRows(
    routeFileId,
    id,
    description,
    path,
    routeNode,
    zipRouteNode,
    {
        walkOnly = false,
        ziplineOnly = false,
        fixedZiplineRoute,
        fixedRouteNode,
        fixedApproachPath,
        fixedDeparturePath,
    } = {},
) {
    const zipNote = walkOnly ? "仅允许步行" : ziplineOnly ? "仅允许使用滑索" : "允许使用滑索";
    return [
        {
            RouteFileId: routeFileId,
            Node: routeNode,
            Description: `${description}${ziplineOnly ? "，仅允许使用滑索" : ""}(${id})`,
            ActionParam: rawJson({path, zip: false, heading_source: "camera"}),
        },
        {
            RouteFileId: routeFileId,
            Node: zipRouteNode,
            Description: `${description}，${zipNote}(${id})`,
            ActionParam: rawJson({path, zip: true, heading_source: "camera"}),
        },
        ...(fixedZiplineRoute && fixedRouteNode
            ? [
                  {
                      RouteFileId: routeFileId,
                      Node: fixedRouteNode,
                      Description: `${description}，使用固定滑索（${id}）`,
                      ActionParam: rawJson({
                          path: buildFixedPath(path),
                          zip: true,
                          heading_source: "camera",
                          fixed_zipline_route: fixedZiplineRoute,
                          ...(fixedApproachPath ? {fixed_approach_path: fixedApproachPath} : {}),
                          ...(fixedDeparturePath ? {fixed_departure_path: fixedDeparturePath} : {}),
                      }),
                  },
              ]
            : []),
    ];
}

export default [
    ...depots.flatMap((depot) => [
        ...buildRows(
            depot.routeFileId,
            depot.id,
            `AutoDelivery 仓储路线：前往${depot.name}仓储节点`,
            depot.path,
            depot.routeNode,
            depot.zipRouteNode,
            depot,
        ),
        ...(depot.retryRouteNode
            ? [
                  {
                      RouteFileId: depot.routeFileId,
                      Node: depot.retryRouteNode,
                      Description: `AutoDelivery 仓储站位修正路线：${depot.name}仓储节点(${depot.id})`,
                      ActionParam: rawJson({path: depot.retryPath, heading_source: "camera"}),
                  },
              ]
            : []),
    ]),
    ...destinations.flatMap((destination) => [
        ...buildRows(
            destination.routeFileId,
            destination.id,
            `AutoDelivery 终点路线：从${destination.depotName}仓储节点前往${destination.name.zh_cn}`,
            destination.path,
            destination.routeNode,
            destination.zipRouteNode,
            destination,
        ),
        ...(destination.retryRouteNode
            ? [
                  {
                      RouteFileId: destination.routeFileId,
                      Node: destination.retryRouteNode,
                      Description: `AutoDelivery 终点站位修正路线：${destination.name.zh_cn}(${destination.id})`,
                      ActionParam: rawJson({path: destination.retryPath, heading_source: "camera"}),
                  },
              ]
            : []),
    ]),
];
