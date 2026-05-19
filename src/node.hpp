
/*=============================================================================
  Copyright (c) 2016, INRIA, France

  Distributed under the MIT License (See accompanying file LICENSE).
  
  The research leading to this code has been partially funded by the 
  European Commission under FP7 programme project #611068.
=============================================================================*/

#ifndef __MDBQL_NODE_HPP_INCLUDED__
#define __MDBQL_NODE_HPP_INCLUDED__

#include <string>
#include <vector>
#include <typeinfo>
#include <memory>

#include "json.hpp"

namespace mdbql {

struct Node : std::enable_shared_from_this<Node> {
	
	enum {
		NODE, NODE_STMT, NODE_EXPR, NODE_OPER, NODE_QEP, NODE_ERR
	} nodeType = NODE;
	
	template <typename T>
	const T* cast() const
	{
		return dynamic_cast<const T*>(this);
	}
	
	template <typename T>
	T* cast()
	{
		return dynamic_cast<T*>(this);
	}
	
	template <typename T>
	bool is() const
	{
		return typeid(*this) == typeid(T);
	}
	
	template <typename T>
	bool is_or_extends() const
	{
		return cast<T>() != 0;
	}
	
	virtual json::Object to_json() const { return json::Object(); }
	virtual std::string to_sql() const { return ""; }
	
	virtual bool parameterized() const { return false; }
};

typedef std::shared_ptr<Node> NodePtr;
typedef std::vector<NodePtr> NodeList;

typedef std::vector< std::string > StringList;

typedef int RefFlags;

}  // namespace mdbql

#endif // __MDBQL_NODE_HPP_INCLUDED__
