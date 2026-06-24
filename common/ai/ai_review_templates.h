/*
 * KiCad AI - 评审模板系统
 * 预定义的硬件工程评审方向及其对应的 LLM prompt
 */
#ifndef AI_REVIEW_TEMPLATES_H
#define AI_REVIEW_TEMPLATES_H

#include <map>
#include <vector>
#include <wx/string.h>

struct REVIEW_TEMPLATE
{
    wxString name;        // 模板名称
    wxString description; // 简要描述
    wxString prompt;      // 注入 system prompt 的评审指导
};

struct REVIEW_GROUP
{
    wxString label;                       // 分组标签："原理图评审" / "PCB评审"
    std::vector<REVIEW_TEMPLATE> templates;
};

/// 获取所有预定义的评审模板
std::vector<REVIEW_GROUP> get_review_templates();

/// 根据名称查找模板，返回 prompt（找不到返回空）
wxString find_template_prompt( const wxString& aName );

#endif
