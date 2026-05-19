
/*=============================================================================
  Copyright (c) 2016, INRIA, France

  Distributed under the MIT License (See accompanying file LICENSE).
  
  The research leading to this code has been partially funded by the 
  European Commission under FP7 programme project #611068.
=============================================================================*/

#ifndef __MDBQL_EXPRESSION_HPP_INCLUDED__
#define __MDBQL_EXPRESSION_HPP_INCLUDED__

#include <string>
#include <vector>

#include "node.hpp"
#include "types.hpp"
#include "utils.hpp"
#include "refmap.hpp"
#include "aggrmap.hpp"

namespace mdbql {

namespace expr {

struct Expression : Node
{
	enum ExprType {
		 ATTRIBUTE_REF,  CONST,   PARAM,   FUNCTION,
	MAX_TYPE };
	
	std::string exprTypeNames[MAX_TYPE] = {
		"colref",       "const", "param", "func",
	};
	
	struct Context {
		Context( IContext& stmtctx, RefMap& refmap, AggrMap& aggrmap, const StringList& relrefs, int tblpos, bool allowAggregates )
			: stmtctx( stmtctx ), refmap( refmap ), aggrmap( aggrmap ), relrefs(relrefs), tblpos(tblpos), allowAggregates(allowAggregates)
		{}
		
		Context( IContext& stmtctx, RefMap& refmap, const StringList& relrefs, int tblpos )
			: stmtctx( stmtctx ), refmap( refmap ), aggrmap( aggrmapDummy ), relrefs(relrefs), tblpos(tblpos), allowAggregates(false)
		{}
		
		IContext& stmtctx;
		RefMap& refmap;
		AggrMap& aggrmap;
		
		const StringList& relrefs;
		int tblpos;
		bool allowAggregates;
		
		NodePtr selectNode;
		
		bool IN_target = false;
		
	private:
		AggrMap aggrmapDummy;
	};
	
	virtual json::Object to_json() const;
	
	virtual bool parameterized() const { return hasParameters; }

/*	virtual void analyze( ... );
 *		- do what buildRefMap does
 *		- analyze usage of aggregates: identify aggregate subtrees and subtrees that must be present in group by; reject nested aggregates; set the aggregate flag
 *		- derive the datatype
 *		- check datatype compatibilities
 *		- check the invariance of the expression
 *		- if inside a named expression, use tblpos to get the datatype of params
 */

	virtual void analyze( Context exprctx, NodePtr& holder );
	virtual bool equals( NodePtr rhs ) const;
	virtual NodePtr duplicate( RefMap& refmap ) const = 0;
	virtual bool substitute( const NodeList& columns, NodePtr& holder, RefMap& refmap, bool extref );
	
	Expression( ExprType exprType ) : exprType( exprType ) { nodeType = NODE_EXPR; }
	
	// parse-time members
	ExprType exprType;
	std::string alias;
	enum Order { ORDER_NONE, ORDER_ASC, ORDER_DESC } order = ORDER_NONE;
	
	// analyze-time members
	DataType datatype = TYPE_UNKNOWN; // the expression datatype; in case of scalar functions, this is the type of the first column
	std::vector<DataType> signature;  // in case of arrays - the types of the elements, if known
	bool invariant = true;
	bool hasParameters = false;
	bool hasAggregates = false;
};

struct AttributeRef : Expression
{
	virtual json::Object to_json() const;
	virtual std::string to_sql() const;
	
	virtual void analyze( Context exprctx, NodePtr& holder );
	virtual bool equals( NodePtr rhs ) const;
	virtual NodePtr duplicate( RefMap& refmap ) const;
	virtual bool substitute( const NodeList& columns, NodePtr& holder, RefMap& refmap, bool extref );
	
	AttributeRef() : Expression( ATTRIBUTE_REF ) {}
	AttributeRef( const std::string& attrName )
		: Expression( ATTRIBUTE_REF )
	{
		colref.push_back(attrName);
	}
	
	std::vector<std::string> colref;
	
	int columnIndex = -1;
	int operandIndex = -1;
	
	// these are used for RefMap propagation
	unsigned columnCount = 0;
	bool extref = false;
};

struct Const : Expression
{
	virtual json::Object to_json() const;
	virtual std::string to_sql() const;
	
	virtual bool equals( NodePtr rhs ) const;
	virtual NodePtr duplicate( RefMap& refmap ) const;

	Const() :                       Expression( CONST )                                { datatype = TYPE_NULL; }
	Const( bool v ) :               Expression( CONST ), value( v ? "true" : "false" ) { datatype = TYPE_BOOL; }
	Const( int v ) :                Expression( CONST ), value( to_string(v) )         { datatype = TYPE_INT; }
	Const( long long v ) :          Expression( CONST ), value( to_string(v) )         { datatype = TYPE_LONG; }
	Const( double v ) :             Expression( CONST ), value( to_string(v) )         { datatype = TYPE_FLOAT; }
	Const( const std::string& v ) : Expression( CONST ), value( v )                    { datatype = TYPE_STRING; }

	Const( const std::string& v, DataType datatype )
	  : Expression( CONST ), value( v )
	{ this->datatype = datatype; }
	
	std::string value;
};

struct Param : Expression
{
	virtual json::Object to_json() const;
	virtual std::string to_sql() const;
	
	virtual void analyze( Context exprctx, NodePtr& holder );
	virtual bool equals( NodePtr rhs ) const;
	virtual NodePtr duplicate( RefMap& refmap ) const;
	
	Param() : Expression( PARAM ) {}
	
	std::string name;
};

struct Function : Expression
{
	virtual json::Object to_json() const;
	virtual std::string to_sql() const;

	virtual void analyze( Context exprctx, NodePtr& holder );
	virtual bool equals( NodePtr rhs ) const;
	virtual NodePtr duplicate( RefMap& refmap ) const;
	virtual bool substitute( const NodeList& columns, NodePtr& holder, RefMap& refmap, bool extref );
	
	Function() : Expression( FUNCTION ) {}
	Function( unsigned i ) : Expression( FUNCTION ), operands( i ) {}
	Function( const std::string& function )
		: Expression( FUNCTION ), function( function ) {}
	Function( const std::string& function, unsigned i )
		: Expression( FUNCTION ), function( function ), operands( i ) {}
	Function( const std::string& function, const NodeList& operands )
		: Expression( FUNCTION ), function( function ), operands( operands ) {}
	
	bool checkForAggregate( Context exprctx, NodePtr& holder );
	bool checkForCall( Context exprctx );
	bool equijoinCondition( const StringList& relrefs1, const StringList& relrefs2, NodeList& attrefs1, NodeList& attrefs2 );
	
	std::string function;
	NodeList operands;
	
	NodePtr call;
	bool scalar = false;
};

struct Operation : Function
{
	virtual std::string to_sql() const;
	
	virtual NodePtr duplicate( RefMap& refmap ) const;
	
	Operation( const std::string& oper, const NodePtr& operand ) : Function(1)
	{ function = oper; operands[0] = operand; }

	Operation( const std::string& oper, const NodePtr& lhs, const NodePtr& rhs ) : Function(2)
	{ function = oper; operands[0] = lhs; operands[1] = rhs; }
};

struct FuncCase : Function
{
	virtual std::string to_sql() const;
	
	virtual NodePtr duplicate( RefMap& refmap ) const;
	
	FuncCase( const NodeList& operands ) : Function("CASE", operands) {}
};

struct FuncCast : Function
{
	virtual json::Object to_json() const;
	virtual std::string to_sql() const;
	
	virtual NodePtr duplicate( RefMap& refmap ) const;

	FuncCast( const NodePtr& operand, DataType datatype ) : Function(1)
	{ function = "CAST"; operands[0] = operand; this->datatype = datatype; }
};

struct InValues : Function
{
	virtual json::Object to_json() const;
	virtual std::string to_sql() const;
	
	virtual NodePtr duplicate( RefMap& refmap ) const;

	InValues( const NodePtr& operand ) : Function("IN")
	{
		operands.push_back(operand);
		datatype = TYPE_BOOL;
	}
};

struct InSelect : Function
{
	virtual json::Object to_json() const;
	virtual std::string to_sql() const;

	virtual void analyze( Context exprctx, NodePtr& holder );
	virtual bool equals( NodePtr rhs ) const;
	virtual NodePtr duplicate( RefMap& refmap ) const;
	
	InSelect() : Function("IN")
	{ datatype = TYPE_BOOL; }
	
	InSelect( const NodePtr& operand ) : Function("IN")
	{
		operands.push_back(operand);
		datatype = TYPE_BOOL;
	}
	
	NodePtr subselect;
};

} // namespace expr

} // namespace mdbql

#endif // __MDBQL_EXPRESSION_HPP_INCLUDED__
