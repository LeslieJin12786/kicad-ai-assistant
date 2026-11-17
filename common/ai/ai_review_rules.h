/*
 * KiCad AI - 评审规则（用户自定义提醒）
 * 存储在 %APPDATA%/kicad/ai_review_rules.txt
 */
#ifndef AI_REVIEW_RULES_H
#define AI_REVIEW_RULES_H

#include <wx/string.h>

/// 获取规则文件路径
wxString ai_review_rules_path();

/// 加载规则文本（完整内容）
wxString ai_review_rules_load();

/// 保存规则文本
void ai_review_rules_save( const wxString& aText );

/// 确保规则文件存在（不存在则创建示例）
void ai_review_rules_ensure_exists();

/// 将规则格式化为 system prompt 片段
wxString ai_review_rules_for_prompt();

#endif
