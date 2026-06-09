/*
 * This program source code file is part of KiCad, a free EDA CAD application.
 *
 * Copyright The KiCad Developers, see AUTHORS.txt for contributors.
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 */

#include "dialog_ai_layout_analysis.h"

#include <board.h>
#include <core/typeinfo.h>
#include <pcb_edit_frame.h>
#include <pcb_track.h>

#include <wx/button.h>
#include <wx/font.h>
#include <wx/sizer.h>
#include <wx/textctrl.h>


DIALOG_AI_LAYOUT_ANALYSIS::DIALOG_AI_LAYOUT_ANALYSIS( PCB_EDIT_FRAME* aParent ) :
        DIALOG_SHIM( aParent, wxID_ANY, _( "AI Layout Analysis" ),
                     wxDefaultPosition, wxSize( 500, 400 ),
                     wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER ),
        m_frame( aParent )
{
    wxBoxSizer* mainSizer = new wxBoxSizer( wxVERTICAL );

    m_resultText = new wxTextCtrl( this, wxID_ANY, wxEmptyString,
                                   wxDefaultPosition, wxDefaultSize,
                                   wxTE_MULTILINE | wxTE_READONLY | wxTE_RICH2 );

    wxFont monoFont( 10, wxFONTFAMILY_TELETYPE, wxFONTSTYLE_NORMAL, wxFONTWEIGHT_NORMAL );
    m_resultText->SetFont( monoFont );
    m_resultText->SetValue( _( "Click \"Analyze Current Board\" to start.\n"
                               "It will return basic layout statistics." ) );

    mainSizer->Add( m_resultText, 1, wxEXPAND | wxALL, 10 );

    wxBoxSizer* buttonSizer = new wxBoxSizer( wxHORIZONTAL );

    m_analyzeBtn = new wxButton( this, wxID_ANY, _( "Analyze Current Board" ) );
    m_analyzeBtn->Bind( wxEVT_BUTTON, &DIALOG_AI_LAYOUT_ANALYSIS::onAnalyzeClicked, this );
    buttonSizer->Add( m_analyzeBtn, 0, wxRIGHT, 10 );

    wxButton* closeBtn = new wxButton( this, wxID_CLOSE, _( "Close" ) );
    closeBtn->Bind( wxEVT_BUTTON, [this]( wxCommandEvent& )
    {
        EndModal( wxID_CLOSE );
    } );
    buttonSizer->Add( closeBtn, 0 );

    mainSizer->Add( buttonSizer, 0, wxALIGN_CENTER_HORIZONTAL | wxBOTTOM, 10 );

    SetSizer( mainSizer );
    Layout();

    finishDialogSettings();
}


DIALOG_AI_LAYOUT_ANALYSIS::~DIALOG_AI_LAYOUT_ANALYSIS()
{
}


void DIALOG_AI_LAYOUT_ANALYSIS::onAnalyzeClicked( wxCommandEvent& aEvent )
{
    wxUnusedVar( aEvent );

    if( !m_frame )
    {
        m_resultText->SetValue( _( "Error: No PCB editor frame available." ) );
        return;
    }

    BOARD* board = m_frame->GetBoard();

    if( !board )
    {
        m_resultText->SetValue( _( "Error: No board loaded." ) );
        return;
    }

    int footprintCount = static_cast<int>( board->Footprints().size() );

    int trackCount = 0;
    int viaCount   = 0;

    for( PCB_TRACK* t : board->Tracks() )
    {
        if( t->Type() == PCB_VIA_T )
            viaCount++;
        else
            trackCount++;
    }

    unsigned netCount = board->GetNetCount();

    wxString msg;
    msg.Printf( "%s\n\n"
                "  %-20s %d\n"
                "  %-20s %d\n"
                "  %-20s %d\n"
                "  %-20s %u\n",
                _( "Board Analysis Results" ),
                _( "Footprint count:" ), footprintCount,
                _( "Track count:" ), trackCount,
                _( "Via count:" ), viaCount,
                _( "Net count:" ), netCount );

    m_resultText->SetValue( msg );
}
