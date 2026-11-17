/*
 * KiCad PCB 几何分析引擎 — DRC详情 + 坐标提取 + 网络间距 + 智能上下文
 */
#pragma once
#include <nlohmann/json.hpp>
#include <vector>
#include <wx/string.h>

class BOARD;
class BOARD_STACKUP;

namespace PcbGeom
{
    // D1: 提取完整 DRC 违规详情（JSON 数组）
    nlohmann::json extractDrcDetails( BOARD* aBoard, int aMaxViolations = 100 );

    // D2: 提取元件/焊盘/走线/覆铜坐标（精简格式）
    nlohmann::json extractGeometry( BOARD* aBoard );

    // D2: 提取层叠物理参数
    nlohmann::json extractLayerStackup( BOARD* aBoard );

    // D3: 计算关键跨网络间距（阈值 mm）
    nlohmann::json computeNetSpacings( BOARD* aBoard, double aThresholdMm = 5.0, int aMaxPairs = 50 );

    // D4: 构建智能上下文（按重要性排序，控制 token 数量）
    wxString buildSmartContext( BOARD* aBoard, int aMaxTokens = 5000 );

    // D5: 估算走线载流能力 (A)，基于 IPC-2221
    double ipc2221TraceCurrent( double aWidthMm, double aThicknessOz = 1.0, double aTempRise = 10.0 );
}

namespace SchExt
{
    // D5: 原理图增强 — 引脚分类 + 未连接引脚 + 电源网络估算
    struct SchExtData { nlohmann::json json; bool ok=false; };
    SchExtData extractSchExtensions( class SCHEMATIC* aSch );
}
