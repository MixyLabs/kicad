/*
 * This program source code file is part of KiCad, a free EDA CAD application.
 *
 * Copyright The KiCad Developers, see AUTHORS.txt for contributors.
 *
 * This program is free software: you can redistribute it and/or modify it
 * under the terms of the GNU General Public License as published by the
 * Free Software Foundation, either version 3 of the License, or (at your
 * option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but
 * WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */

#include "bus_label_builder.h"

#include <algorithm>
#include <map>
#include <set>

#include <project/net_settings.h>


namespace
{

/// Split "TX12" into "TX" and 12.  Names without a stem, without trailing digits, or whose
/// number has a leading zero (which a bus vector would drop) are not numbered.
bool splitNumbered( const wxString& aName, wxString* aStem, long* aIndex )
{
    size_t digitsStart = aName.length();

    while( digitsStart > 0 && wxIsdigit( aName[digitsStart - 1] ) )
        digitsStart--;

    size_t digits = aName.length() - digitsStart;

    if( digitsStart == 0 || digits == 0 || digits > 9 )
        return false;

    if( digits > 1 && aName[digitsStart] == '0' )
        return false;

    *aStem = aName.Left( digitsStart );
    return aName.Mid( digitsStart ).ToLong( aIndex );
}


wxString escapeMember( const wxString& aName )
{
    wxString escaped = aName;
    escaped.Replace( wxT( " " ), wxT( "\\ " ) );
    return escaped;
}


bool vectorExpandsTo( const wxString& aVector, const std::vector<wxString>& aNames )
{
    wxString              name;
    std::vector<wxString> members;

    return NET_SETTINGS::ParseBusVector( aVector, &name, &members ) && members == aNames;
}

} // namespace


BUS_LABEL_BUILDER::BUS_LABEL_BUILDER( const std::vector<wxString>& aNetNames )
{
    std::set<wxString> seen;

    for( const wxString& name : aNetNames )
    {
        if( !name.IsEmpty() && seen.insert( name ).second )
            m_netNames.push_back( name );
    }

    // A prefix shared by every net, as in DUT.TMS / DUT.TDO.  Needs at least two nets and a
    // non-empty member part, and must not itself look like bus syntax.
    if( m_netNames.size() >= 2 )
    {
        wxString prefix = m_netNames.front().BeforeFirst( '.' );

        bool shared = !prefix.IsEmpty() && prefix != m_netNames.front()
                      && prefix.find_first_of( wxT( " {}[]" ) ) == wxString::npos;

        for( const wxString& name : m_netNames )
        {
            if( !shared )
                break;

            shared = name.StartsWith( prefix + wxT( "." ) ) && name.length() > prefix.length() + 1;
        }

        if( shared )
            m_commonPrefix = prefix;
    }

    for( const wxString& name : m_netNames )
        m_members.push_back( m_commonPrefix.IsEmpty() ? name
                                                      : name.Mid( m_commonPrefix.length() + 1 ) );
}


std::vector<wxString> BUS_LABEL_BUILDER::buildTokens( bool aCompact ) const
{
    std::vector<wxString> tokens;

    if( !aCompact )
    {
        for( const wxString& member : m_members )
            tokens.push_back( escapeMember( member ) );

        return tokens;
    }

    // Every index used with each stem, and the name it came from.
    std::map<wxString, std::map<long, wxString>> numbered;

    for( const wxString& member : m_members )
    {
        wxString stem;
        long     index;

        if( splitNumbered( member, &stem, &index ) )
            numbered[stem][index] = member;
    }

    std::set<wxString> stemsDone;

    for( const wxString& member : m_members )
    {
        wxString stem;
        long     index;

        if( !splitNumbered( member, &stem, &index ) )
        {
            tokens.push_back( escapeMember( member ) );
            continue;
        }

        // All members sharing a stem go where the first of them is, as ascending runs.
        if( !stemsDone.insert( stem ).second )
            continue;

        const std::map<long, wxString>& indices = numbered[stem];

        for( auto it = indices.begin(); it != indices.end(); )
        {
            std::vector<wxString> run = { it->second };
            long                  first = it->first;
            long                  last = first;

            for( ++it; it != indices.end() && it->first == last + 1; ++it )
            {
                last = it->first;
                run.push_back( it->second );
            }

            wxString vector = wxString::Format( wxT( "%s[%ld..%ld]" ), escapeMember( stem ),
                                                first, last );

            if( run.size() >= 2 && vectorExpandsTo( vector, run ) )
            {
                tokens.push_back( vector );
            }
            else
            {
                for( const wxString& name : run )
                    tokens.push_back( escapeMember( name ) );
            }
        }
    }

    return tokens;
}


wxString BUS_LABEL_BUILDER::format( const wxString& aBusName,
                                    const std::vector<wxString>& aTokens ) const
{
    wxString name = m_commonPrefix.IsEmpty() ? aBusName : m_commonPrefix;

    // A lone vector is a bus by itself; anything else needs a group.
    if( name.IsEmpty() && aTokens.size() == 1 && aTokens.front().EndsWith( wxT( "]" ) ) )
        return aTokens.front();

    wxString label = name + wxT( "{" );

    for( size_t i = 0; i < aTokens.size(); ++i )
    {
        if( i > 0 )
            label += wxT( " " );

        label += aTokens[i];
    }

    return label + wxT( "}" );
}


bool BUS_LABEL_BUILDER::ExpandLabel( const wxString& aLabel, std::vector<wxString>* aNetNames )
{
    wxString              name;
    std::vector<wxString> members;

    aNetNames->clear();

    if( NET_SETTINGS::ParseBusVector( aLabel, &name, &members ) )
    {
        *aNetNames = members;
        return true;
    }

    if( !NET_SETTINGS::ParseBusGroup( aLabel, &name, &members ) )
        return false;

    wxString prefix = name.IsEmpty() ? wxString() : name + wxT( "." );

    for( const wxString& member : members )
    {
        wxString              vectorName;
        std::vector<wxString> vectorMembers;

        if( NET_SETTINGS::ParseBusVector( member, &vectorName, &vectorMembers ) )
        {
            for( const wxString& vectorMember : vectorMembers )
                aNetNames->push_back( prefix + vectorMember );
        }
        else
        {
            aNetNames->push_back( prefix + member );
        }
    }

    return true;
}


bool BUS_LABEL_BUILDER::describes( const wxString& aLabel, const wxString& aBusName ) const
{
    std::vector<wxString> expanded;

    if( !ExpandLabel( aLabel, &expanded ) )
        return false;

    wxString prefix = m_commonPrefix.IsEmpty() && !aBusName.IsEmpty() ? aBusName + wxT( "." )
                                                                      : wxString();

    std::vector<wxString> expected;

    for( const wxString& name : m_netNames )
        expected.push_back( prefix + name );

    std::sort( expanded.begin(), expanded.end() );
    std::sort( expected.begin(), expected.end() );

    return expanded == expected;
}


wxString BUS_LABEL_BUILDER::GetLabel( const wxString& aBusName ) const
{
    if( m_netNames.empty() )
        return wxEmptyString;

    for( bool compact : { true, false } )
    {
        wxString label = format( aBusName, buildTokens( compact ) );

        if( describes( label, aBusName ) )
            return label;
    }

    return wxEmptyString;
}
