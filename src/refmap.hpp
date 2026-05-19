
/*=============================================================================
  Copyright (c) 2016, INRIA, France

  Distributed under the MIT License (See accompanying file LICENSE).
  
  The research leading to this code has been partially funded by the 
  European Commission under FP7 programme project #611068.
=============================================================================*/

#ifndef __MDBQL_REFMAP_HPP_INCLUDED__
#define __MDBQL_REFMAP_HPP_INCLUDED__

#include <list>
#include <map>
#include <functional>

#include "context.hpp"

namespace mdbql {

struct RefMap : IParamMap
{
	DataType initialize( const IContext& ctx, const StringList& relrefs, NodePtr attributeRef, bool allowExtref = false );
	
	void addAttributeRef( NodePtr attributeRef );
	
	bool merge( const RefMap& rhs, bool transient = false ); // return false in case of no change to *this
	RefMap filter( const StringList& relrefs ) const;
	bool isSubsetOf( const StringList& relrefs ) const;
	void project( NodeList& columns, int operandIndex, bool atLeaf = false );
	bool substitute( const NodeList& what, const NodeList& with );
	
	virtual bool parameterized() const;
	virtual void addParam( NodePtr param );
	virtual void substituteParams( StringList& parentNames, std::vector< ParamDef >& paramDefs, const std::function< std::string( const std::string& ) >& genName );
	
	StringList extractRelrefs() const;
	
private:
	
	struct AttRef {
		NodePtr node;
		bool transient = false;
		bool useOperandIndex = false;
	};
	typedef std::list< AttRef > AttRefList;
	typedef std::vector< AttRefList > ColMap;
	typedef std::map< std::string, ColMap > RelMap;
	
	typedef std::map< std::string, std::list< NodePtr > > ParamMap;
	
	RelMap relmap;
	ParamMap parammap;
	bool extref = false;
};

}  // namespace mdbql

#endif // __MDBQL_REFMAP_HPP_INCLUDED__
