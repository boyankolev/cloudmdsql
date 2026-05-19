
/*=============================================================================
  Copyright (c) 2016, INRIA, France

  Distributed under the MIT License (See accompanying file LICENSE).
  
  The research leading to this code has been partially funded by the 
  European Commission under FP7 programme project #611068.
=============================================================================*/

#ifndef __MDBQL_EXECPLAN_HPP_INCLUDED__
#define __MDBQL_EXECPLAN_HPP_INCLUDED__

#include "node.hpp"
#include "refmap.hpp"

namespace mdbql {

namespace qep {

struct QEP : Node
{
	virtual json::Object to_json() const;
	
	void compact();
	
	QEP() { nodeType = NODE_QEP; }
	
	NodeList subs;
	NodePtr plan;
};

struct SubPlan : Node
{
	virtual json::Object to_json() const;

	SubPlan() { nodeType = NODE_QEP; }

	std::string name;
	std::vector<ParamDef> params;    // duplicated in Transform and Native
	std::vector<ParamDef> signature; // duplicated in Transform and Native
	NodePtr plan;
	RefFlags refFlags;
};

struct Operator : Node
{
	enum OperType {
		 PROJECT,   SELECT,   AGGR,   SORT,   LIMIT,   JOIN,   UNION,   INSERT,   UPDATE,   DELETE,   EXECUTE,   CREATE,   DROP,   CALL,   PYTHON,   NATIVE,   TRANSFORM,   NESTED,   TABLEREF,   ACTIONREF,
	MAX_TYPE };
	
	std::string operTypeNames[MAX_TYPE] = {
		"PROJECT", "SELECT", "AGGR", "SORT", "LIMIT", "JOIN", "UNION", "INSERT", "UPDATE", "DELETE", "EXECUTE", "CREATE", "DROP", "CALL", "PYTHON", "NATIVE", "TRANSFORM", "NESTED", "TABLEREF", "ACTIONREF"
	};
	
	virtual json::Object to_json() const;
	
	virtual bool parameterized() const { return hasParameters; }
	
	virtual void applyCatalog( IContext& ctx, int tblpos );
	virtual void applyRefMap( RefMap refmap, NodePtr& holder, int operandIndex = -1 );
	virtual bool pushdown( IContext& ctx, NodePtr operation, NodePtr& holder, NodeList& result );
	virtual void compact( NodePtr& holder );
	
	virtual void treeRefMap( RefMap& refmap );
	
	Operator( OperType operType, unsigned i = 0 ) : operType( operType ), operands( i )
	{ nodeType = NODE_OPER; }
	
	void mergeRefs();
	
	// parse-time members
	OperType operType;
	NodeList operands;
	
	// analyze-time members
	StringList relrefs;
	bool extref = false;
	RefMap refmap;
	bool hasParameters = false;
};

struct Project : Operator
{
	virtual json::Object to_json() const;
	
	virtual void applyRefMap( RefMap refmap, NodePtr& holder, int operandIndex = -1 );
	virtual bool pushdown( IContext& ctx, NodePtr operation, NodePtr& holder, NodeList& result );
	virtual void compact( NodePtr& holder );
	
	Project( const NodePtr& operand ) : Operator( PROJECT, 1 )
	{ operands[0] = operand; }
	
	void mergeWithOperand();
	std::vector<ParamDef> inferSignature();
	
	NodeList columns;
	StringList colNames;
	bool distinct = false;
};

struct Select : Operator
{
	virtual json::Object to_json() const;
	
	virtual void applyRefMap( RefMap refmap, NodePtr& holder, int operandIndex = -1 );
	virtual bool pushdown( IContext& ctx, NodePtr operation, NodePtr& holder, NodeList& result );
	virtual void compact( NodePtr& holder );
	
	NodePtr duplicate( RefMap& refmap ) const;
	NodePtr duplicate() const;
	
	Select( const NodePtr& operand ) : Operator( SELECT, 1 )
	{ operands[0] = operand; }
	
	void mergeWithOperand();
	bool equijoinCondition();
	
	NodePtr filter;
	
	std::string bindJoinOuterTable;
	NodeList bindJoinOuterKeys;
	StringList references;
	
	bool conservativePushdown = false;
};

struct Aggregate : Operator
{
	virtual json::Object to_json() const;
	
	virtual void applyRefMap( RefMap refmap, NodePtr& holder, int operandIndex = -1 );
	virtual bool pushdown( IContext& ctx, NodePtr operation, NodePtr& holder, NodeList& result );
	
	Aggregate( const NodePtr& operand ) : Operator( AGGR, 1 )
	{ operands[0] = operand; }
	
	NodeList groupby;
	NodeList aggregates;
};

struct Sort : Operator
{
	virtual json::Object to_json() const;
	
	virtual void applyRefMap( RefMap refmap, NodePtr& holder, int operandIndex = -1 );
	virtual bool pushdown( IContext& ctx, NodePtr operation, NodePtr& holder, NodeList& result );
	
	Sort( const NodePtr& operand ) : Operator( SORT, 1 )
	{ operands[0] = operand; }
	
	NodeList columns;
	std::vector<bool> colOrders;
};

struct Limit : Operator
{
	virtual json::Object to_json() const;
	
	virtual bool pushdown( IContext& ctx, NodePtr operation, NodePtr& holder, NodeList& result );
	
	Limit( const NodePtr& operand, NodePtr limit ) : Operator( LIMIT, 1 ), limit( limit )
	{ operands[0] = operand; }
	
	NodePtr limit;
};

struct Join: Operator
{
	enum JoinType {
		 INNER,   LEFT,   RIGHT,   FULL,   CROSS,
	MAX_JOIN_TYPE };
	
	std::string joinTypeNames[MAX_JOIN_TYPE] = {
		"INNER", "LEFT", "RIGHT", "FULL", "CROSS"
	};

	virtual json::Object to_json() const;
	
	virtual void applyCatalog( IContext& ctx, int tblpos );
	virtual void applyRefMap( RefMap refmap, NodePtr& holder, int operandIndex = -1 );
	virtual bool pushdown( IContext& ctx, NodePtr operation, NodePtr& holder, NodeList& result );
	
	Join( JoinType joinType, const NodePtr& lhs, const NodePtr& rhs ) : Operator( JOIN, 2 ), joinType( joinType )
	{ operands[0] = lhs; operands[1] = rhs; }
	
	void setJoinMethod( char side, const std::string& method );
	void processJoinMethod( IContext& ctx, int tblpos );
	void applyBindJoin( RefMap refmap );
	bool shallApplyBindJoin();
	
	// parse-time members
	JoinType joinType;
	NodePtr condition;
	std::string joinMethod;
	bool explicitJoin = false;
	
	// analyze-time members
	NodeList pushedFilters;
	
	// members for processing bind join
	IContext* p_ctx = 0; // save the context - will need it at build phase
	unsigned outerOperand;
	std::string outerName;
	NodePtr bindJoinFilter;
	
	// build-time members
	NodeList result; // list of colrefs
};

struct Union: Operator
{
	virtual json::Object to_json() const;
	
	virtual bool pushdown( IContext& ctx, NodePtr operation, NodePtr& holder, NodeList& result );
	
	Union( const NodePtr& lhs, const NodePtr& rhs, bool distinct ) : Operator( UNION, 2 ), distinct(distinct)
	{ operands[0] = lhs; operands[1] = rhs; hasParameters = lhs->parameterized() || rhs->parameterized(); }
	
	bool distinct;
};

struct Insert: Operator
{
	Insert( const NodePtr& source, const NodePtr& target ) : Operator( INSERT, 2 )
	{ this->operands[0] = source; this->operands[1] = target; }
};

struct Update: Operator
{
	Update( const NodePtr& source, const NodePtr& target ) : Operator( UPDATE, 2 )
	{ this->operands[0] = source; this->operands[1] = target; }
};

struct Delete: Operator
{
	Delete( const NodePtr& operand ) : Operator( DELETE, 1 )
	{ this->operands[0] = operand; }
};

struct Execute: Operator
{
	Execute( const NodeList& operands ) : Operator( EXECUTE )
	{ this->operands = operands; }
};

struct Create: Operator
{
	virtual json::Object to_json() const;
	
	Create() : Operator( CREATE )
	{}
	
	std::string name;
	std::vector<ParamDef> signature;
	std::vector<ParamDef> params;
	StringList references;
	StringList joinedon;
	std::string datastore;
};

struct Drop: Operator
{
	virtual json::Object to_json() const;
	
	Drop() : Operator( DROP )
	{}
	
	std::string name;
};

struct Call : Operator
{
	struct Param
	{
		std::string name;
		NodePtr value; // expr::Const or expr::Param
	};
	
	virtual json::Object to_json() const;
	
	virtual bool pushdown( IContext& ctx, NodePtr operation, NodePtr& holder, NodeList& result );
	
	NodePtr duplicate( RefMap& refmap ) const;
	
	Call() : Operator( CALL ) {}
	
	std::string subName;
	std::vector<Param> params;
};

struct Python : Operator
{
	virtual json::Object to_json() const;
	
	Python() : Operator( PYTHON ) {}
	
	std::string code;
	std::vector<ParamDef> params;
	std::vector<ParamDef> signature;
	StringList references;
};

struct Native : Operator
{
	virtual json::Object to_json() const;
	
	Native() : Operator( NATIVE ) {}
	
	std::string datastore;
	std::string code;
	std::vector<ParamDef> params;
	std::vector<ParamDef> signature;
	StringList references;
	StringList joinedon;
};

struct Transform : Operator
{
	virtual json::Object to_json() const;
	
	Transform( const NodePtr& operand ) : Operator( TRANSFORM, 1 )
	{ operands[0] = operand; }
	
	std::string datastore;
	std::vector<ParamDef> params;
	std::vector<ParamDef> signature;
	StringList references;
};

struct Nested : Operator
{
	virtual json::Object to_json() const;
	
	virtual void applyCatalog( IContext& ctx, int tblpos );
	virtual void applyRefMap( RefMap refmap, NodePtr& holder, int operandIndex = -1 );
	virtual bool pushdown( IContext& ctx, NodePtr operation, NodePtr& holder, NodeList& result );
	
	Nested( const NodePtr& operand ) : Operator( NESTED, 1 )
	{ operands[0] = operand; }
	
	std::string name;
	std::string alias;
};

struct TableRef : Operator
{
	virtual json::Object to_json() const;
	
	virtual void applyCatalog( IContext& ctx, int tblpos );
	virtual void applyRefMap( RefMap refmap, NodePtr& holder, int operandIndex = -1 );
	virtual bool pushdown( IContext& ctx, NodePtr operation, NodePtr& holder, NodeList& result );
	
	TableRef( const std::string& name ) : Operator( TABLEREF ), name( name ) {}
	
	std::string name;
	std::string alias;
	
	NodeList args;
	
	NodePtr call;
};

struct ActionRef : Operator
{
	virtual void applyCatalog( IContext& ctx, int tblpos );
	virtual void applyRefMap( RefMap refmap, NodePtr& holder, int operandIndex = -1 );
	
	ActionRef( const std::string& name ) : Operator( ACTIONREF ), name( name ) {}
	
	std::string name;
	
	NodeList args;
	
	NodePtr call;
};

NodePtr checkForCall( const std::string tblname, IContext& ctx, const NodeList& args, unsigned& calltblpos );

} // namespace qep

} // namespace mdbql

#endif // __MDBQL_EXECPLAN_HPP_INCLUDED__
