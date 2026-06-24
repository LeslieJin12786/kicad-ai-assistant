/* KiCad AI - 图片工具实现 */
#include "ai_image_utils.h"
#include <wx/base64.h>
#include <wx/file.h>
#include <wx/filename.h>
#include <wx/image.h>
#include <wx/log.h>
#include <wx/mstream.h>

wxString AI_IMAGE::imageToBase64DataUrl( const wxString& aPath, int aMaxWidth )
{
    wxFileName fn( aPath );
    if( !fn.FileExists() )
    {
        wxLogDebug( wxT("AI_IMAGE: file not found: %s"), aPath );
        return wxEmptyString;
    }

    // Read raw bytes
    wxFile file( aPath );
    size_t fsize = file.Length();
    if( fsize == 0 || fsize > 10*1024*1024 ) // skip >10MB
        return wxEmptyString;

    std::vector<unsigned char> buf( fsize );
    file.Read( buf.data(), fsize );

    wxString mime = getMimeType( aPath );
    if( mime.IsEmpty() )
        return wxEmptyString;

    // Try to load + rescale as wxImage
    wxMemoryInputStream mis( buf.data(), fsize );
    wxImage img( mis, wxBITMAP_TYPE_ANY );
    if( img.IsOk() && img.GetWidth() > aMaxWidth )
    {
        int newH = img.GetHeight() * aMaxWidth / img.GetWidth();
        img.Rescale( aMaxWidth, newH, wxIMAGE_QUALITY_HIGH );
    }

    // Re-encode as JPEG for compact transfer
    if( img.IsOk() )
    {
        wxMemoryOutputStream mos;
        img.SaveFile( mos, wxBITMAP_TYPE_JPEG );
        wxStreamBuffer* sb = mos.GetOutputStreamBuffer();
        size_t sz = sb->GetBufferSize();
        if( sz > 0 && sz < 5*1024*1024 )
        {
            const unsigned char* data = reinterpret_cast<const unsigned char*>(sb->GetBufferStart());
            wxString b64 = wxBase64Encode( data, sz );
            return wxT("data:image/jpeg;base64,") + b64;
        }
    }

    // Fallback: use original bytes
    size_t encodeSize = std::min( fsize, (size_t)3*1024*1024 );
    wxString b64 = wxBase64Encode( buf.data(), encodeSize );
    return mime + wxT(";base64,") + b64;
}


bool AI_IMAGE::isValidImage( const wxString& aPath )
{
    return !getMimeType( aPath ).IsEmpty();
}


wxString AI_IMAGE::getMimeType( const wxString& aPath )
{
    wxFileName fn( aPath );
    wxString ext = fn.GetExt().Lower();
    if( ext==wxT("jpg")||ext==wxT("jpeg") ) return wxT("data:image/jpeg");
    if( ext==wxT("png") ) return wxT("data:image/png");
    if( ext==wxT("webp") ) return wxT("data:image/webp");
    return wxEmptyString;
}
