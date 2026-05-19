
/*=============================================================================
  Copyright (c) 2016, INRIA, France

  Distributed under the MIT License (See accompanying file LICENSE).
  
  The research leading to this code has been partially funded by the 
  European Commission under FP7 programme project #611068.
=============================================================================*/

#ifndef __MDBQL_STATEMENT_HPP_INCLUDED__
#define __MDBQL_STATEMENT_HPP_INCLUDED__

#include "node.hpp"
#include "context.hpp"
#include "aggrmap.hpp"
#include "callback.hpp"

#include <queue>
#include <map>
#include <functional>

namespace mdbql {

namespace stmt {

struct Statement : Node
{
	Statement() { nodeType = NODE_STMT; }
	
	virtual bool parameterized() const { return hasParameters; }
	
	virtual void analyze( IContext& ctx, int tblpos ) = 0;
	virtual NodePtr build() = 0;
	virtual bool pushdown( NodePtr operation, NodeList& result ) = 0;
	
	virtual NodePtr analyzeAndBuild( IContext& ctx, int tblpos )
	{
		this->analyze( ctx, tblpos );
		return this->build();
	};
	
	bool distinct;
	NodePtr limit;
	NodeList orderList;

	bool analyzed = false;
	std::vector<ParamDef> inferredSignature;
	bool hasParameters = false; // used only in Select and Union
};

struct NamedExpr
{
	enum ExprType {
		TBL_NATIVE, TBL_PYTHON, TBL_SQL, ACT_NATIVE, ACT_PYTHON, ACT_SQL,
	MAX_TYPE };
	
	void analyze( IContext& ctx, int tblpos );
	void setRefFlags( const std::function< bool (int) >& validateReferrer );
	NodePtr build();
	bool pushdown( NodePtr operation, NodePtr call );
	
	std::string generateParamName( const std::string& tryName, StringList& generatedNames );
	
	ExprType exprType;
	std::string name;
	std::vector<ParamDef> signature;
	std::vector<ParamDef> params;
	StringList references;
	StringList joinedon;
	std::string datastore;
	NodePtr plan;
	
	Index colIndex;
	Index paramIndex;
	
	bool internal = false;
	RefFlags refFlags = 0;
	json::Object schema;
	
	std::map< IContext::RefFlag, std::vector<int> > referrers;
	
private:
	bool tryNativePushdown( NodePtr operation );
	
	static const std::string genprmPrefix;
	unsigned genprmCount = 0;
};

typedef std::shared_ptr<NamedExpr> NamedExprPtr;
typedef std::vector<NamedExprPtr> ExprList;

struct Query : Node
{
	NodePtr build( CallbackPtr callback );
	
	ExprList exprs;
	NodePtr plan;
	bool disablePushdown;
	
	StringList references;
	
	StringList usedNames; // TODO: might be insufficient as named tables can be used as functions too
	
	Index exprIndex;
	
	typedef struct { NodePtr operation; unsigned tblpos; NodePtr call; } PushdownCandidate;
	std::queue< PushdownCandidate > pushdownCandidates;

private:
	void processPushdownCandidates();
};

struct Select : Statement
{
	virtual json::Object to_json() const;
	
	virtual void analyze( IContext& ctx, int tblpos );
	virtual NodePtr build();
	virtual bool pushdown( NodePtr operation, NodeList& result );
	
	NodePtr getPlan() const
	{ return analyzedPlan; }
	
	NodeList selectList;
	NodeList fromList;
	NodePtr  whereClause;
	NodeList groupList;
	NodePtr  havingClause;

private:
	ContextPtr ctx;
	AggrMap aggrMap;
	NodePtr analyzedPlan;
	bool hasCountAll = false;
	
	NodePtr processFromWhere( int tblpos, StringList& relrefs );
	void processFilterClause( NodePtr filterClause, NodeList& filterList, int tblpos, const StringList& relrefs, bool allowAggregates );
	NodePtr processFilterList( NodePtr operand, NodeList& filterList );
	
	NodePtr createSorting( int tblpos, const StringList& relrefs, const NodeList& projColumns );
	NodePtr createAggregation( int tblpos, const StringList& relrefs );
	NodePtr createTopProjection( int tblpos, const StringList& relrefs );
};

struct Union : Statement
{
	virtual void analyze( IContext& ctx, int tblpos );
	virtual NodePtr build();
	virtual bool pushdown( NodePtr operation, NodeList& result );
	
	Union( const NodePtr& lhs, const NodePtr& rhs ) : lhs(lhs), rhs(rhs) {}
	
	NodePtr lhs;
	NodePtr rhs;

private:
	NodePtr sorting;
	NodePtr createSorting( bool extref );
};

struct Insert : Statement
{
	virtual void analyze( IContext& ctx, int tblpos );
	virtual NodePtr build();
	virtual bool pushdown( NodePtr operation, NodeList& result );
	
	NodePtr source;
	NodePtr target;
};

struct Update : Statement
{
	virtual void analyze( IContext& ctx, int tblpos );
	virtual NodePtr build();
	virtual bool pushdown( NodePtr operation, NodeList& result );
	
	NodePtr source;
	NodePtr target;
};

struct Delete : Statement
{
	virtual void analyze( IContext& ctx, int tblpos );
	virtual NodePtr build();
	virtual bool pushdown( NodePtr operation, NodeList& result );
	
	NodePtr target;
};

struct Execute : Statement
{
	virtual void analyze( IContext& ctx, int tblpos );
	virtual NodePtr build();
	virtual bool pushdown( NodePtr operation, NodeList& result );
	
	NodeList operands;
};

struct DDL : Node
{
	enum Type { CREATE, DROP } type;
	std::string name;
};

} // namespace stmt

} // namespace mdbql

#endif // __MDBQL_STATEMENT_HPP_INCLUDED__
