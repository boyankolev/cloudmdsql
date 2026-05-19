
/*=============================================================================
  Copyright (c) 2016, INRIA, France

  Distributed under the MIT License (See accompanying file LICENSE).
  
  The research leading to this code has been partially funded by the 
  European Commission under FP7 programme project #611068.
=============================================================================*/

#ifndef __MDBQL_MDBQL_HPP_INCLUDED__
#define __MDBQL_MDBQL_HPP_INCLUDED__

#include <string>

namespace mdbql {

std::string compile( const std::string& query );
bool setCapability( const std::string& datastore, const std::string& jsonSchema );

}  // namespace mdbql

#endif // __MDBQL_MDBQL_HPP_INCLUDED__
