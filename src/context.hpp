
/*=============================================================================
  Copyright (c) 2016, INRIA, France

  Distributed under the MIT License (See accompanying file LICENSE).
  
  The research leading to this code has been partially funded by the 
  European Commission under FP7 programme project #611068.
=============================================================================*/

#ifndef __MDBQL_CONTEXT_HPP_INCLUDED__
#define __MDBQL_CONTEXT_HPP_INCLUDED__

#include <functional>
#include <string>
#include <list>
#include <unordered_map>

#include "node.hpp"
#include "types.hpp"

namespace mdbql {

template< typename _Key, typename _Tp >
using Map = std::unordered_map< _Key, _Tp >;

typedef Map< std::string, unsigned > Index;

struct IParamMap
{
	virtual bool parameterized() const = 0;
	virtual void addParam( NodePtr param ) = 0;
	virtual void substituteParams( StringList& parentNames, std::vector< ParamDef >& paramDefs, const std::function< std::string( const std::string& ) >& genName ) = 0;
};

struct IContext
{
	struct ColDef
	{
		std::string relref;
		unsigned tblpos;
		unsigned colpos;
		DataType datatype;
	};
	
	enum RefFlag
	{
		refAsTable  = 1,
		refAsScalar = 2,
		refAsAction = 4,
		
		refMultiple = 128
	};
	
	virtual bool findTable( unsigned& tblpos, const std::string& name ) const = 0; // returns false if not found
	virtual bool findColumn( ColDef& col, unsigned tblpos, const std::string& name ) const = 0; // returns false if not found
	virtual bool findColumn( ColDef& col, unsigned tblpos, unsigned colpos ) const = 0; // returns false if not found
	virtual bool findParam( ParamDef& param, unsigned tblpos, unsigned parampos ) const = 0; // returns false if not found
	virtual bool findParam( ParamDef& param, unsigned tblpos, const std::string& paramname ) const = 0; // returns false if not found
	virtual unsigned getTableSize( unsigned tblpos ) const = 0;
	virtual unsigned getParamCount( unsigned tblpos ) const = 0;
	virtual bool hasExtrefs( int tblpos ) const = 0;
	
	virtual bool addAlias( const std::string& relref, unsigned tblpos ) = 0; // returns false if alias already exists
	virtual bool findAlias( unsigned& tblpos, const std::string& relref ) const = 0; // returns false if not found
	
	virtual void addReference( int tblpos, unsigned calltblpos, RefFlag refflag, bool updateSignature ) = 0;
	virtual void addPushdownCandidate( NodePtr operation, const std::string& tblname, NodePtr call ) = 0;
	virtual void pushdown( NodePtr operation, const std::string& tblname, NodePtr call ) = 0;
	
	virtual NodeList expandColumns( const std::string& relref ) const = 0;
	virtual NodeList expandColumns( const StringList& relrefs ) const = 0;
	virtual bool findColumn( ColDef& col, const StringList& relrefs, const std::string& name ) const = 0; // returns false if not found, throws if found twice
	
	virtual unsigned createSubPlan( const std::string& name, bool internal ) = 0; // creates a placeholder for named expression
	virtual std::string createSubPlan( NodePtr subplan, int tblposParent, bool internal, bool useParentCtx ) = 0; // inserts a named expression into the catalog and returns a generated name
	virtual std::string createOuterSubPlan( NodePtr bound ) = 0; // creates a named expression for the outer side of a bind join considering a suggested name, if any
	virtual void replaceSubPlan( const std::string& tblname, NodePtr subplan ) = 0;
	
	virtual void propagateParams( IParamMap& refmap, const std::string& tblname, NodePtr call ) = 0;
	
	virtual bool disablePushdown() const = 0;
	virtual bool disableReferenceAnalysis() const = 0;
};

typedef std::shared_ptr<IContext> ContextPtr;

}  // namespace mdbql

#endif // __MDBQL_CONTEXT_HPP_INCLUDED__
