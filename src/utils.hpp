
/*=============================================================================
  Copyright (c) 2016, INRIA, France

  Distributed under the MIT License (See accompanying file LICENSE).
  
  The research leading to this code has been partially funded by the 
  European Commission under FP7 programme project #611068.
=============================================================================*/

#ifndef __MDBQL_UTILS_HPP_INCLUDED__
#define __MDBQL_UTILS_HPP_INCLUDED__

#include <string>
#include <sstream>
#include <cctype>

namespace mdbql {

inline std::string upcase( const std::string& s )
{
	std::string result = s;
	for ( unsigned i = 0; i < s.length(); ++i )
		result[i] = std::toupper( s[i] );
	return result;
}

inline std::string downcase( const std::string& s )
{
	std::string result = s;
	for ( unsigned i = 0; i < s.length(); ++i )
		result[i] = std::tolower( s[i] );
	return result;
}

template < typename T >
std::string to_string( T v )
{
	std::ostringstream str;
	str << v;
	return str.str();
}

inline std::string replace( const std::string& str, const std::string& what, const std::string& with )
{
	std::string result;
	std::string::size_type pos = 0, prevpos = 0;
	while ((pos = str.find(what, prevpos)) != std::string::npos)
	{
		result += str.substr(prevpos, pos - prevpos);
		result += with;
		prevpos = pos + what.length();
	}
	result += str.substr(prevpos);
	return result;
}

inline std::string indent( const std::string& str )
{
	return replace( str, "\n", "\n\t" );
}

inline std::string escape( const std::string& str, char escapeSymbol, const std::string& escapeWhat, const std::string& escapeHow )
{
	std::string result;
	
	for ( unsigned i = 0 ; i < str.length() ; ++i ) {
		std::string::size_type pos = escapeWhat.find( str[i] );
		if ( pos == std::string::npos )
			result += str[i];
		else
			(result += escapeSymbol) += escapeHow[pos];
	}
	
	return result;
}

inline std::string unescape( const std::string& str, char escapeSymbol, const std::string& escapeWhat, const std::string& escapeHow )
{
	std::string result;
	
	for ( unsigned i = 0 ; i < str.length() ; ++i ) {
		
		if ( str[i] == escapeSymbol ) {
			if ( i+1 >= str.length() )
				return result + escapeSymbol; // or maybe throw?
			
			std::string::size_type pos = escapeHow.find( str[i+1] );
			if ( pos == std::string::npos )
				result += escapeSymbol; // or maybe throw?
			else {
				result += escapeWhat[pos];
				++i;
			}
			
		} else
			result += str[i];
	}
	
	return result;
}

template <typename Elem, typename List>
inline bool in_list( const Elem& elem, const List& list )
{
	for ( typename List::const_iterator it = list.begin() ; it != list.end() ; ++it )
		if ( elem == *it )
			return true;
	return false;
}

template <typename List>
inline void merge_lists( List& toList, const List& fromList )
{
	for ( typename List::const_iterator it = fromList.begin() ; it != fromList.end() ; ++it )
		if ( !in_list( *it, toList) )
			toList.push_back( *it );
}

template <typename IntType>
void swap_int( IntType& a, IntType& b )
{
	b ^= a ^= b ^= a;
}

}  // namespace mdbql

#endif // __MDBQL_UTILS_HPP_INCLUDED__
