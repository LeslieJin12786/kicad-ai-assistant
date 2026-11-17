/* KiCad PCB 几何分析引擎 — 完整实现 D1-D5 */
#include "pcb_geometry_analyzer.h"
#include <ai/ai_api_client.h>
#include <board.h>
#include <board_design_settings.h>
#include <board_stackup_manager/board_stackup.h>
#include <footprint.h>
#include <pad.h>
#include <pcb_marker.h>
#include <pcb_track.h>
#include <zone.h>
#include <drc/drc_item.h>
#include <layer_ids.h>
#include <netinfo.h>
#include <nlohmann/json.hpp>
#include <wx/log.h>
#include <cmath>
#include <map>
#include <set>

// D1 helpers
static const char* severityLabel( SEVERITY s )
{
    if( s == RPT_SEVERITY_ERROR )   return "error";
    if( s == RPT_SEVERITY_WARNING ) return "warning";
    if( s == RPT_SEVERITY_EXCLUSION ) return "exclusion";
    return "info";
}

// D3: point-to-point distance in mm
static double dist2d( const VECTOR2I& a, const VECTOR2I& b )
{
    double dx = ( a.x - b.x ) / 1e6;
    double dy = ( a.y - b.y ) / 1e6;
    return std::sqrt( dx*dx + dy*dy );
}

// D3: point-to-segment distance
static double distPointToSeg( const VECTOR2I& p, const VECTOR2I& a, const VECTOR2I& b )
{
    double px=p.x/1e6, py=p.y/1e6, ax=a.x/1e6, ay=a.y/1e6, bx=b.x/1e6, by=b.y/1e6;
    double abx=bx-ax, aby=by-ay, apx=px-ax, apy=py-ay;
    double t = (apx*abx + apy*aby) / (abx*abx + aby*aby + 1e-12);
    t = std::max(0.0, std::min(1.0, t));
    double cx=ax+t*abx, cy=ay+t*aby;
    return std::sqrt( (px-cx)*(px-cx) + (py-cy)*(py-cy) );
}

namespace PcbGeom {

nlohmann::json extractDrcDetails( BOARD* aBoard, int aMax )
{
    nlohmann::json arr = nlohmann::json::array();
    int count = 0;
    for( PCB_MARKER* m : aBoard->Markers() )
    {
        if( count >= aMax ) break;
        if( m->IsTreatedAsExcluded() ) continue; // skip excluded, focus on active violations

        auto rc = m->GetRCItem();
        if( !rc ) continue;

        nlohmann::json v;
        v["severity"] = severityLabel( m->GetSeverity() );
        v["code"] = rc->GetErrorCode();
        v["message"] = rc->GetErrorMessage( false ).ToStdString();
        VECTOR2I pos = m->GetPosition();
        v["pos_mm"] = { pos.x/1e6, pos.y/1e6 };
        arr.push_back( v );
        count++;
    }
    return arr;
}

nlohmann::json extractGeometry( BOARD* aBoard )
{
    nlohmann::json j;
    auto& ds = aBoard->GetDesignSettings();

    // Board outline
    nlohmann::json outline = nlohmann::json::array();
    SHAPE_POLY_SET bPoly;
    if( aBoard->GetBoardPolygonOutlines( bPoly, false ) && bPoly.OutlineCount() > 0 )
    {
        for( auto& pt : bPoly.COutline( 0 ).CPoints() )
            outline.push_back( { pt.x/1e6, pt.y/1e6 } );
    }
    j["outline_mm"] = outline;

    // Footprints with pad positions
    nlohmann::json fps = nlohmann::json::array();
    for( FOOTPRINT* fp : aBoard->Footprints() )
    {
        nlohmann::json f;
        f["ref"] = fp->GetReference().ToStdString();
        VECTOR2I fpos = fp->GetPosition();
        f["pos_mm"] = { fpos.x/1e6, fpos.y/1e6 };
        f["layer"] = aBoard->GetLayerName( fp->GetLayer() ).ToStdString();
        nlohmann::json pads = nlohmann::json::array();
        for( PAD* pad : fp->Pads() )
        {
            nlohmann::json p;
            VECTOR2I pp = pad->GetPosition();
            p["num"] = pad->GetNumber().ToStdString();
            p["pos_mm"] = { pp.x/1e6, pp.y/1e6 };
            p["size_mm"] = { pad->GetSizeX()/1e6, pad->GetSizeY()/1e6 };
            if( pad->GetNet() ) p["net"] = pad->GetNet()->GetNetname().ToStdString();
            pads.push_back( p );
        }
        f["pads"] = pads;
        fps.push_back( f );
    }
    j["footprints"] = fps;

    // Tracks (key segments only — first/current point for each)
    nlohmann::json tracks = nlohmann::json::array();
    int tc = 0;
    for( PCB_TRACK* t : aBoard->Tracks() )
    {
        if( tc++ > 200 ) break;
        nlohmann::json tr;
        tr["start_mm"] = { t->GetStartX()/1e6, t->GetStartY()/1e6 };
        tr["end_mm"] = { t->GetEndX()/1e6, t->GetEndY()/1e6 };
        tr["width_mm"] = t->GetWidth()/1e6;
        tr["layer"] = aBoard->GetLayerName( t->GetLayer() ).ToStdString();
        if( t->GetNet() ) tr["net"] = t->GetNet()->GetNetname().ToStdString();
        tr["type"] = (t->Type()==PCB_VIA_T)?"via":"track";
        tracks.push_back( tr );
    }
    j["tracks_top200"] = tracks;

    return j;
}

nlohmann::json extractLayerStackup( BOARD* aBoard )
{
    nlohmann::json layers = nlohmann::json::array();
    BOARD_STACKUP stackup = aBoard->GetStackupOrDefault();
    for( int i = 0; i < aBoard->GetCopperLayerCount(); i++ )
    {
        PCB_LAYER_ID lid = static_cast<PCB_LAYER_ID>( i );
        nlohmann::json l;
        l["name"] = aBoard->GetLayerName( lid ).ToStdString();

        // Find dielectric below this copper layer
        for( const auto& item : stackup.GetList() )
        {
            if( item->GetBrdLayerId() == lid )
            {
                l["thickness_mm"] = item->GetThickness() / 1e6;
                break;
            }
        }
        if( i < aBoard->GetCopperLayerCount() - 1 )
        {
            // Dielectric between this layer and next
            for( const auto& item : stackup.GetList() )
            {
                if( item->GetType() == BS_ITEM_TYPE_DIELECTRIC
                    && item->GetBrdLayerId() == lid )
                {
                    l["dielectric_below_mm"] = item->GetThickness() / 1e6;
                    l["dielectric_material"] = item->GetMaterial().ToStdString();
                    break;
                }
            }
        }
        layers.push_back( l );
    }
    return layers;
}

nlohmann::json computeNetSpacings( BOARD* aBoard, double aThresholdMm, int aMaxPairs )
{
    // Collect all conductive points by net
    struct Pt { VECTOR2I pos; wxString ref; wxString pinNum; };
    std::map<int, std::vector<Pt>> netPoints;

    for( FOOTPRINT* fp : aBoard->Footprints() )
        for( PAD* pad : fp->Pads() )
            if( pad->GetNet() && pad->GetNet()->GetNetCode() > 0 )
                netPoints[pad->GetNet()->GetNetCode()].push_back(
                    { pad->GetPosition(), fp->GetReference(), pad->GetNumber() } );

    for( PCB_TRACK* t : aBoard->Tracks() )
        if( t->GetNet() && t->GetNet()->GetNetCode() > 0 )
            netPoints[t->GetNet()->GetNetCode()].push_back(
                { t->GetStart(), wxT(""), wxT("") } );

    // Compare every pair of different nets
    struct NetPair { int a,b; double d; wxString la,lb; };
    std::vector<NetPair> pairs;
    std::vector<int> netCodes;
    for( auto& [code, pts] : netPoints ) if( pts.size() > 0 ) netCodes.push_back( code );

    for( size_t i = 0; i < netCodes.size(); i++ )
    {
        for( size_t j = i+1; j < netCodes.size(); j++ )
        {
            int ca = netCodes[i], cb = netCodes[j];
            double minD = 1e9;
            wxString la, lb;
            for( auto& pa : netPoints[ca] )
            {
                for( auto& pb : netPoints[cb] )
                {
                    double d = dist2d( pa.pos, pb.pos );
                    if( d < minD ) { minD = d; la = pa.ref+wxT(".")+pa.pinNum; lb = pb.ref+wxT(".")+pb.pinNum; }
                }
            }
            if( minD < aThresholdMm )
                pairs.push_back( { ca, cb, minD, la, lb } );
        }
    }

    std::sort( pairs.begin(), pairs.end(), [](auto& a,auto& b){return a.d < b.d;} );

    nlohmann::json arr = nlohmann::json::array();
    for( int k = 0; k < std::min( aMaxPairs, (int)pairs.size() ); k++ )
    {
        auto& np = pairs[k];
        NETINFO_ITEM* na = aBoard->FindNet( np.a );
        NETINFO_ITEM* nb = aBoard->FindNet( np.b );
        nlohmann::json p;
        p["net_a"] = na ? na->GetNetname().ToStdString() : wxString::Format(wxT("Net-%d"),np.a).ToStdString();
        p["net_b"] = nb ? nb->GetNetname().ToStdString() : wxString::Format(wxT("Net-%d"),np.b).ToStdString();
        p["min_dist_mm"] = std::round(np.d*1000)/1000;
        p["location"] = (np.la + wxT(" <-> ") + np.lb).ToStdString();
        int required = aBoard->GetDesignSettings().m_MinClearance / 1000; // IU→micron→mm approximation
        p["below_design_rule"] = ( np.d < required/1000.0 );
        arr.push_back( p );
    }
    return arr;
}

double ipc2221TraceCurrent( double aWidthMm, double aThicknessOz, double aTempRise )
{
    // IPC-2221: I = k * ΔT^0.44 * (W*Th)^0.725 for external
    // k ≈ 0.048 for external layers
    double area = aWidthMm * aThicknessOz * 0.035; // convert oz to mm
    return 0.048 * std::pow( aTempRise, 0.44 ) * std::pow( area, 0.725 );
}

wxString buildSmartContext( BOARD* aBoard, int aMaxTokens )
{
    wxString ctx;
    auto append = [&]( const wxString& s, int weight=1 ){
        if( AI_API_CLIENT::estimateTokens(ctx+s) < aMaxTokens ) ctx += s;
    };

    // D1: DRC violations
    auto drc = extractDrcDetails( aBoard, 30 );
    if( !drc.empty() )
    {
        ctx += wxT( "=== DRC违规详情 ===\n" );
        for( auto& v : drc )
        {
            wxString line;
            line.Printf( wxT( "[%s] %s  位置:[%.1f,%.1f]mm\n" ),
                         wxString::FromUTF8(v["severity"].get<std::string>()),
                         wxString::FromUTF8(v["message"].get<std::string>()),
                         v["pos_mm"][0].get<double>(), v["pos_mm"][1].get<double>() );
            append( line, 3 );
        }
    }

    // D2: Pad coordinates (key pads on important nets)
    ctx += wxT( "\n=== 焊盘坐标与网络归属 ===\n" );
    int padCount = 0;
    for( FOOTPRINT* fp : aBoard->Footprints() )
    {
        for( PAD* pad : fp->Pads() )
        {
            if( !pad->GetNet() || pad->GetNet()->GetNetCode() <= 0 ) continue;
            if( padCount++ >= 100 ) break;
            wxString line;
            line.Printf( wxT( "%s.%s  net=%s  pos=(%.2f,%.2f)mm  size=(%.2fx%.2f)mm\n" ),
                         fp->GetReference(), pad->GetNumber(),
                         pad->GetNet()->GetNetname(),
                         pad->GetPosition().x/1e6, pad->GetPosition().y/1e6,
                         pad->GetSizeX()/1e6, pad->GetSizeY()/1e6 );
            append( line, 1 );
        }
        if( padCount >= 100 ) break;
    }

    // D2: Tracks on key nets (top 10 nets by track count)
    std::map<int,int> netTrackCount;
    for( PCB_TRACK* t : aBoard->Tracks() )
        if( t->GetNet() && t->GetNet()->GetNetCode() > 0 && t->Type() == PCB_TRACE_T )
            netTrackCount[t->GetNet()->GetNetCode()]++;

    std::vector<std::pair<int,int>> sortedNets(netTrackCount.begin(),netTrackCount.end());
    std::sort(sortedNets.begin(),sortedNets.end(),[](auto&a,auto&b){return a.second>b.second;});

    ctx += wxT( "\n=== 关键网络走线段 ===\n" );
    int tc = 0;
    for( auto& [netCode,count] : sortedNets )
    {
        if( tc >= 10 ) break;
        wxString netName = aBoard->FindNet(netCode) ? aBoard->FindNet(netCode)->GetNetname() : wxT("?");
        int segs = 0;
        for( PCB_TRACK* t : aBoard->Tracks() )
        {
            if( t->GetNet() && t->GetNet()->GetNetCode() == netCode && t->Type()==PCB_TRACE_T )
            {
                if( segs++ >= 15 ) break;
                wxString line;
                line.Printf( wxT( "%s  net=%s  (%.1f,%.1f)→(%.1f,%.1f)mm  w=%.2fmm\n" ),
                             aBoard->GetLayerName(t->GetLayer()),
                             netName,
                             t->GetStartX()/1e6, t->GetStartY()/1e6,
                             t->GetEndX()/1e6, t->GetEndY()/1e6,
                             t->GetWidth()/1e6 );
                append( line, 1 );
            }
        }
        tc++;
    }

    // D3: Net spacings
    auto spacings = computeNetSpacings( aBoard, 5.0, 30 );
    if( !spacings.empty() )
    {
        ctx += wxT( "\n=== 关键网络间距 (<5mm) ===\n" );
        for( auto& s : spacings )
        {
            wxString line;
            line.Printf( wxT( "%s ↔ %s: %.3fmm (%s)%s\n" ),
                         wxString::FromUTF8(s["net_a"].get<std::string>()),
                         wxString::FromUTF8(s["net_b"].get<std::string>()),
                         s["min_dist_mm"].get<double>(),
                         wxString::FromUTF8(s["location"].get<std::string>()),
                         s["below_design_rule"].get<bool>() ? wxT(" ⚠低于规则") : wxT("") );
            append( line, 2 );
        }
    }

    // Layer stackup
    auto ly = extractLayerStackup( aBoard );
    if( !ly.empty() )
    {
        ctx += wxT( "\n=== 层叠结构 ===\n" );
        for( auto& l : ly )
        {
            wxString line;
            line.Printf( wxT( "%s: %.3fmm 铜\n" ),
                         wxString::FromUTF8(l["name"].get<std::string>()),
                         l.value("thickness_mm",0.035) );
            if( l.contains("dielectric_below_mm") )
                line += wxString::Format( wxT( "  ↘ 介质:%.3fmm (%s)\n" ),
                         l["dielectric_below_mm"].get<double>(),
                         wxString::FromUTF8(l.value("dielectric_material","FR4")) );
            append( line );
        }
    }

    return ctx;
}

} // namespace PcbGeom
