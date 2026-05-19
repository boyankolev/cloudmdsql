
/*=============================================================================
  Copyright (c) 2016, INRIA, France

  Distributed under the MIT License (See accompanying file LICENSE).
  
  The research leading to this code has been partially funded by the 
  European Commission under FP7 programme project #611068.
=============================================================================*/

#ifndef __MDBQL_ERROR_HPP_INCLUDED__
#define __MDBQL_ERROR_HPP_INCLUDED__

#include <string>

#include "node.hpp"

namespace mdbql {

namespace err {

struct Error : Node
{
	enum ErrType {
		 LEXICAL,   SYNTAX,   SEMANTIC,
	MAX_TYPE } errType;
	
	std::string errTypeNames[MAX_TYPE] = {
		"lexical", "syntax", "semantic"
	};
	
	Error( ErrType errType, const std::string& message = "", const std::string& token = "" )
		: errType( errType ), message( message ), token( token )
	{ nodeType = NODE_ERR; }
	
	virtual json::Object to_json() const
	{
		return json::JSON()
			->add( "status", "error" )
			->add( "type", errTypeNames[errType] + " error" )
			->addIf( message.length(), "error", message )
			->addIf( token.length(), "token", token );
	}
	
	std::string message;
	std::string token;
};

}  // namespace err

}  // namespace mdbql

#endif // __MDBQL_ERROR_HPP_INCLUDED__
