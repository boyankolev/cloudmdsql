
/*=============================================================================
  Copyright (c) 2016, INRIA, France

  Distributed under the MIT License (See accompanying file LICENSE).
  
  The research leading to this code has been partially funded by the 
  European Commission under FP7 programme project #611068.
=============================================================================*/

#ifndef __MDBQL_CALLBACK_HPP_INCLUDED__
#define __MDBQL_CALLBACK_HPP_INCLUDED__

#include <string>
#include <memory>

namespace mdbql {

struct ICallback
{
	typedef std::shared_ptr< ICallback > Ptr;
	
	virtual void report_event( const std::string& tag ) = 0;
	
	virtual std::string to_string() const = 0;
	
	static Ptr create();
};

typedef ICallback::Ptr CallbackPtr;



std::string compileWithCallback( const std::string& query, CallbackPtr callback );

}  // namespace mdbql

#endif // __MDBQL_CALLBACK_HPP_INCLUDED__
