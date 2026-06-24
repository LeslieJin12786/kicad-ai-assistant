/* KiCad AI - 图片工具：压缩 + Base64 编码 */
#pragma once
#include <vector>
#include <wx/string.h>

namespace AI_IMAGE
{
    /// 将图片路径转为 Base64 Data URL (自动压缩)
    /// @aMaxWidth: 最大宽度 px，超出等比缩放
    wxString imageToBase64DataUrl( const wxString& aPath, int aMaxWidth=1024 );

    /// 检查文件是否为支持的图片格式 (JPEG/PNG/WEBP)
    bool isValidImage( const wxString& aPath );

    /// 获取 MIME 类型
    wxString getMimeType( const wxString& aPath );
}
