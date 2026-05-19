
/*=============================================================================
  Copyright (c) 2016, INRIA, France

  Distributed under the MIT License (See accompanying file LICENSE).
  
  The research leading to this code has been partially funded by the 
  European Commission under FP7 programme project #611068.
=============================================================================*/

#ifndef __MDBQL_TYPES_HPP_INCLUDED__
#define __MDBQL_TYPES_HPP_INCLUDED__

#include <string>

#include "node.hpp"

namespace mdbql {

enum DataType {
	TYPE_UNKNOWN,
	TYPE_NULL,
	TYPE_BOOL,
	TYPE_INT,
	TYPE_LONG,
	TYPE_FLOAT,
	TYPE_DOUBLE,
	TYPE_STRING,
	TYPE_DATE,
	TYPE_TIME,
	TYPE_BITARR,
	TYPE_BINARY,
	TYPE_ARRAY,
	TYPE_DICT,
	TYPE_MAX
};

inline std::string type_to_string( DataType dt )
{
	switch ( dt ) {
		case TYPE_UNKNOWN: return "UNKNOWN";
		case TYPE_NULL: return "NULL";
		case TYPE_BOOL: return "BOOL";
		case TYPE_INT: return "INT";
		case TYPE_LONG: return "LONG";
		case TYPE_FLOAT: return "FLOAT";
		case TYPE_DOUBLE: return "DOUBLE";
		case TYPE_STRING: return "STRING";
		case TYPE_DATE: return "DATE";
		case TYPE_TIME: return "TIMESTAMP";
		case TYPE_BITARR: return "BITARRAY";
		case TYPE_BINARY: return "BINARY";
		case TYPE_ARRAY: return "ARRAY";
		case TYPE_DICT: return "DICTIONARY";
	}
	return "UNKNOWN";
}

struct ParamDef
{
	std::string name;
	DataType datatype;
	
	StringList path;
};

bool is_convertible( DataType from_type, DataType to_type );

// if result type is TYPE_MAX, lhs and rhs cannot be combined
DataType get_result_type( DataType lhs_type, DataType rhs_type );

bool is_aggregate( const std::string& func );

DataType validate_function( NodePtr funcnode );

} // namespace mdbql

#endif // __MDBQL_TYPES_HPP_INCLUDED__
