
/*=============================================================================
  Copyright (c) 2016, INRIA, France

  Distributed under the MIT License (See accompanying file LICENSE).
  
  The research leading to this code has been partially funded by the 
  European Commission under FP7 programme project #611068.
=============================================================================*/

#ifdef USE_LATEST
#include <mutex>
#endif

#include "statement.hpp"
#include "utils.hpp"
#include "execplan.hpp"
#include "expression.hpp"
#include "error.hpp"

namespace mdbql {

#ifdef USE_LATEST
static std::mutex capabilityMutex;
typedef std::map< std::string, json::Object > CapabilityMap;
static CapabilityMap capability;
#endif

bool setCapability( const std::string& datastore, const std::string& jsonSchema )
{
#ifdef USE_LATEST
	json::Object schema = json::Schema( jsonSchema );
	if ( schema ) {
		capabilityMutex.lock();
		capability[datastore] = schema;
		capabilityMutex.unlock();
		return true;
	}
#endif
	return false;
}

json::Object getCapability( const std::string& datastore ) {
	json::Object retval;
#ifdef USE_LATEST
	if ( datastore != "" ) {
		capabilityMutex.lock();
		CapabilityMap::const_iterator it = capability.find( datastore );
		if ( it != capability.end() )
			retval = it->second;
		capabilityMutex.unlock();
	}
#endif
	return retval;
}

struct ParamPropagator
{
	ParamPropagator( IParamMap& refmap, stmt::NamedExpr& tbl )
		: refmap(refmap), tbl(tbl)
	{}
	
	void prepare()
	{
		StringList childParamNames;
		refmap.substituteParams( parentParamNames, childParamDefs, std::bind(&stmt::NamedExpr::generateParamName, &tbl, std::placeholders::_1, childParamNames) );
	}
	
	void propagate( NodePtr call )
	{
		unsigned offset = tbl.params.size();
		qep::Call * c = call->cast<qep::Call>();
		
		for ( unsigned i = 0 ; i < parentParamNames.size() ; ++i ) {
			expr::Param * p = new expr::Param();
			p->name = parentParamNames[i];
			p->datatype = childParamDefs[i].datatype;
			qep::Call::Param callParam = { childParamDefs[i].name, NodePtr(p) };
			c->params.push_back( callParam );
			c->refmap.addParam( callParam.value );
			
			tbl.params.push_back( childParamDefs[i] );
			tbl.paramIndex[ childParamDefs[i].name ] = offset + i;
		}
	}
	
	bool hasUntypedParams() const
	{
		for ( unsigned i = 0 ; i < childParamDefs.size() ; ++i )
			if ( childParamDefs[i].datatype == TYPE_UNKNOWN )
				return true;
		return false;
	}
	
private:
	IParamMap& refmap;
	stmt::NamedExpr& tbl;
	
	StringList parentParamNames;
	std::vector<ParamDef> childParamDefs;
};

struct Context : IContext
{
	Context( stmt::Query& q ) : q(q), exprIndex(q.exprIndex)
	{
		processNamedExprs();
		processUsedNames();
	}
	
	Context( const Context& that ) : q(that.q), exprIndex(that.exprIndex), gentblCount(that.gentblCount)
	{}
	
	virtual bool findTable( unsigned& tblpos, const std::string& name ) const
	{
		Index::const_iterator it = exprIndex.find( name );
		if ( it == exprIndex.end() )
			return false;
		tblpos = it->second;
		return true;
	}
	
	virtual bool findColumn( ColDef& col, unsigned tblpos, const std::string& name ) const
	{
		if ( tblpos >= q.exprs.size() )
			return false;
		
		Index::const_iterator it = q.exprs[tblpos]->colIndex.find( name );
		if ( it == q.exprs[tblpos]->colIndex.end() )
			return false;
		col.tblpos = tblpos;
		col.colpos = it->second;
		col.datatype = q.exprs[tblpos]->signature[col.colpos].datatype;
		return true;
	}
	
	virtual bool findColumn( ColDef& col, unsigned tblpos, unsigned colpos ) const
	{
		if ( tblpos >= q.exprs.size() )
			return false;
		
		if ( colpos >= q.exprs[tblpos]->signature.size() )
			return false;
		
		col.tblpos = tblpos;
		col.colpos = colpos;
		col.datatype = q.exprs[tblpos]->signature[col.colpos].datatype;
		return true;
	}
	
	virtual bool findParam( ParamDef& param, unsigned tblpos, unsigned parampos ) const
	{
		if ( tblpos >= q.exprs.size() )
			return false;
		
		if ( parampos >= q.exprs[tblpos]->params.size() )
			return false;
		
		param = q.exprs[tblpos]->params[parampos];
		return true;
	}
	
	virtual bool findParam( ParamDef& param, unsigned tblpos, const std::string& paramname ) const
	{
		if ( tblpos >= q.exprs.size() )
			return false;
		
		Index::const_iterator it = q.exprs[tblpos]->paramIndex.find( paramname );
		if ( it == q.exprs[tblpos]->paramIndex.end() )
			return false;
		
		param = q.exprs[tblpos]->params[ it->second ];
		return true;
	}
	
	virtual unsigned getTableSize( unsigned tblpos ) const
	{
		if ( tblpos >= q.exprs.size() )
			return 0;
		return q.exprs[tblpos]->signature.size();
	}
	
	virtual unsigned getParamCount( unsigned tblpos ) const
	{
		if ( tblpos >= q.exprs.size() )
			return 0;
		return q.exprs[tblpos]->params.size();
	}
	
	virtual bool hasExtrefs( int tblpos ) const
	{
		if ( tblpos < 0 ) return false;
		return q.exprs[tblpos]->datastore != "";
	}
	
	virtual bool addAlias( const std::string& relref, unsigned tblpos )
	{
		return relIndex.insert( std::make_pair(relref, tblpos) ).second;
	}
	
	virtual bool findAlias( unsigned& tblpos, const std::string& relref ) const
	{
		Index::const_iterator it = relIndex.find( relref );
		if ( it == relIndex.end() )
			return false;
		tblpos = it->second;
		return true;
	}
	
	virtual void addReference( int tblpos, unsigned calltblpos, RefFlag refflag, bool updateSignature )
	{
		q.exprs[calltblpos]->referrers[refflag].push_back( tblpos );
		
		if ( !updateSignature )
			return;
		
		std::string calltblname = q.exprs[calltblpos]->name;
		
		StringList& references = tblpos < 0 ? q.references : q.exprs[tblpos]->references;
		
		if ( !in_list( calltblname, references ) )
			references.push_back( calltblname );
	}
	
	virtual void addPushdownCandidate( NodePtr operation, const std::string& tblname, NodePtr call )
	{
		unsigned tblpos;
		if ( !findTable( tblpos, tblname ) )
			return;
		
		stmt::Query::PushdownCandidate p = { operation, tblpos, call };
		q.pushdownCandidates.push( p );
	}
	
	virtual void pushdown( NodePtr operation, const std::string& tblname, NodePtr call )
	{
		unsigned tblpos;
		if ( !findTable( tblpos, tblname ) )
			return;
		
		q.exprs[tblpos]->pushdown( operation, call );
	}
	
	virtual bool findColumn( ColDef& col, const StringList& relrefs, const std::string& name ) const
	{
		bool found = false;
		for ( StringList::const_iterator it = relrefs.begin() ; it != relrefs.end() ; ++it ) {
			unsigned tblpos;
			if ( findAlias( tblpos, *it ) && findColumn( col, tblpos, name ) ) {
				if ( found )
					throw err::Error( err::Error::SEMANTIC, "ambiguous column reference", name );
				else {
					found = true;
					col.relref = *it;
				}
			}
		}
		return found;
	}
	
	virtual NodeList expandColumns( const std::string& relref ) const
	{
		unsigned tblpos;
		
		if ( !findAlias( tblpos, relref ) )
			throw err::Error( err::Error::SEMANTIC, "column does not exist", relref + "." );
		
		NodeList retval;
		for ( unsigned i = 0 ; i < q.exprs[tblpos]->signature.size() ; ++i ) {
			expr::AttributeRef * a = new expr::AttributeRef;
			a->colref.push_back( q.exprs[tblpos]->signature[i].name );
			a->colref.push_back( relref );
			a->alias = a->colref[0];
			retval.push_back( NodePtr(a) );
		}
		return retval;
	}
	
	virtual NodeList expandColumns( const StringList& relrefs ) const
	{
		NodeList retval;
		for ( unsigned i = 0 ; i < relrefs.size() ; ++i ) {
			NodeList cols = expandColumns( relrefs[i] );
			retval.insert( retval.end(), cols.begin(), cols.end() );
		}
		return retval;
	}
	
	virtual unsigned createSubPlan( const std::string& name, bool internal )
	{
		if ( exprIndex.find(name) != exprIndex.end() )
			throw err::Error( err::Error::SEMANTIC, "duplicate named expression declaration", name );
		
		unsigned tblposNew = q.exprs.size();
		
		stmt::NamedExprPtr n ( new stmt::NamedExpr );
		n->exprType = stmt::NamedExpr::TBL_SQL;
		n->name = name;
		n->internal = internal;
		exprIndex[name] = tblposNew;
		q.exprs.push_back(n);
		
		return tblposNew;
	}
	
	virtual std::string createOuterSubPlan( NodePtr bound )
	{
		qep::TableRef * t = bound->cast<qep::TableRef>();
		
		if ( t ) {
			unsigned tblpos;
			if ( findTable( tblpos, t->name ) ) {
				stmt::NamedExprPtr e = q.exprs[tblpos];
				if ( e->exprType == stmt::NamedExpr::TBL_NATIVE && e->joinedon.size() > 1 ) {
					std::string name = e->joinedon.back();
					createSubPlan( name, false );
					return name;
				}
			}
		}
		
		return createSubPlan( NodePtr(), -1, false, false );
	}
	
	virtual std::string createSubPlan( NodePtr subplan, int tblposParent, bool internal, bool useParentCtx )
	{
		std::string name = "";
		while ( name == "" || exprIndex.find(name) != exprIndex.end() )
			name = gentblPrefix + to_string(++gentblCount);
		
		unsigned tblposNew = q.exprs.size();
		{
			stmt::NamedExprPtr n ( new stmt::NamedExpr );
			n->exprType = stmt::NamedExpr::TBL_SQL;
			n->name = name;
			n->internal = internal;
			exprIndex[name] = tblposNew;
			
			if ( !useParentCtx && tblposParent >= 0 ) { // inherit parent's parameters
				n->params = q.exprs[tblposParent]->params;
				params_to_index( n->paramIndex, n->params, "parameter", n->name );
			}
			
			q.exprs.push_back(n);
		}
		
		stmt::NamedExpr& n = *q.exprs[tblposNew];
		
		if ( subplan && subplan->nodeType == Node::NODE_STMT ) {
			stmt::Statement * s = subplan->cast<stmt::Statement>();
			
			s->analyze( *this, useParentCtx ? tblposParent : tblposNew );
			if ( !useParentCtx )
				mergeReferences( tblposParent, tblposNew );
			
			n.signature = s->inferredSignature;
			assign_column_names( n );
		}
		
		n.plan = subplan;
		
		return name;
	}
	
	virtual void replaceSubPlan( const std::string& tblname, NodePtr subplan )
	{
		unsigned tblpos;
		if ( !findTable(tblpos, tblname) )
			return;
		
		stmt::NamedExpr& n = *q.exprs[tblpos];
		
		qep::Project * p = subplan->cast<qep::Project>();
		if ( p ) {
			n.signature = p->inferSignature();
			assign_column_names( n );
			n.references = p->relrefs;
		}
		
		n.plan = subplan;
	}
	
	virtual void propagateParams( IParamMap& refmap, const std::string& tblname, NodePtr call )
	{
		unsigned tblpos;
		if ( !findTable(tblpos, tblname) )
			return;
		
		stmt::NamedExpr& n = *q.exprs[tblpos];
		
		ParamPropagator paramPropagator( refmap, n );
		paramPropagator.prepare();
		paramPropagator.propagate( call );
	}
	
	virtual bool disablePushdown() const
	{
		return q.disablePushdown || disableReferenceAnalysis();
	}
	
	virtual bool disableReferenceAnalysis() const
	{
		return q.plan->is<stmt::DDL>()
			|| q.plan->is<qep::Create>()
			|| q.plan->is<qep::Drop>();
	}
	
	stmt::Query& q;
	
	Index& exprIndex;
	Index  relIndex;
	
private:
	
	static void params_to_index( Index& index, const std::vector<ParamDef>& params, const std::string& log_type, const std::string& log_table )
	{
		for ( unsigned pos = 0 ; pos < params.size() ; ++pos ) {
			std::string name = params[pos].name;
			if ( !index.insert( std::make_pair(name, pos) ).second )
				throw err::Error( err::Error::SEMANTIC, "duplicate " + log_type + " definition", log_table + "." + name );
		}
	}
	
	void assign_column_names( stmt::NamedExpr& n )
	{
		for ( unsigned i = 0 ; i < n.signature.size() ; ++i ) {
			std::string& colname = n.signature[i].name;
			if ( colname != "" ) {
				if ( !n.colIndex.insert( std::make_pair(colname, i) ).second )
					colname = "";
			}
		}
		
		unsigned gencol = 0;
		for ( unsigned i = 0 ; i < n.signature.size() ; ++i ) {
			std::string& colname = n.signature[i].name;
			if ( colname == "" ) {
				while ( colname == "" || n.colIndex.find(colname) != n.colIndex.end() )
					colname = gencolPrefix + to_string(++gencol);
				
				n.colIndex[colname] = i;
			}
		}
	}
	
	void processNamedExprs()
	{
		for ( unsigned tblpos = 0 ; tblpos < q.exprs.size() ; ++tblpos ) {
			stmt::NamedExpr& e = *q.exprs[tblpos];
			
			if ( !exprIndex.insert( std::make_pair(e.name, tblpos) ).second )
				throw err::Error( err::Error::SEMANTIC, "duplicate named expression definition", e.name );
			
			params_to_index( e.colIndex, e.signature, "column", e.name );
			params_to_index( e.paramIndex, e.params, "parameter", e.name );
			
			if ( e.joinedon.size() && !disableReferenceAnalysis() )
				for ( unsigned i = 0 ; i < e.joinedon.size() - 1 ; ++i ) {
					ColDef coldef;
					if ( !findColumn( coldef, tblpos, e.joinedon[i] ) )
						throw err::Error( err::Error::SEMANTIC, "column does not exist", e.name + "." + e.joinedon[i] );
				}
			
			e.schema = getCapability( e.datastore );
		}
	}
	
	void mergeReferences( int toTblpos, unsigned fromTblpos )
	{
		StringList& references = toTblpos < 0 ? q.references : q.exprs[toTblpos]->references;
		merge_lists( references, q.exprs[fromTblpos]->references );
	}
	
	void processUsedNames() // resolve references to exprs, call retrieveNamedExpr for the not found ones
	{
		StringList unknownNames;
		for ( StringList::const_iterator it = q.usedNames.begin() ; it != q.usedNames.end() ; ++it )
			if ( exprIndex.find( *it ) == exprIndex.end() )
				unknownNames.push_back( *it );
		
		if ( unknownNames.size() > 0 )
			retrieveNamedExpr( unknownNames );
	}
	
	void retrieveNamedExpr( const StringList& tblrefs ) // TODO: interrogate query engine about stored exprs
	{}
	
	const std::string gentblPrefix = "tbl__";
	unsigned _gentblCount = 0;
	unsigned& gentblCount = _gentblCount;
	
	const std::string gencolPrefix = "col__";
};

struct DependencyGraph
{
	DependencyGraph( Context& ctx )
		: ctx( ctx ), visited( ctx.q.exprs.size(), false )
	{}
	
	void validate()
	{
		RefStack stack;
		for ( unsigned i = 0 ; i < ctx.q.references.size() ; ++i )
			visit( stack, ctx.q.references[i] );
	}
	
	bool isVisited( unsigned tblpos ) const
	{
		return visited[ tblpos ];
	}
	
	bool isVisited( const std::string& exprName ) const
	{
		return visited[ ctx.exprIndex[exprName] ];
	}
	
private:
	typedef std::list< std::string > RefStack;
	
	void visit( RefStack& stack, const std::string& exprName )
	{
		std::string refCycle;
		for ( auto it = stack.begin() ; it != stack.end() ; ++it ) {
			if ( refCycle != "" )
				refCycle += "->" + *it;
			else if ( *it == exprName )
				refCycle = exprName;
		}
		
		if ( refCycle != "" )
			throw err::Error( err::Error::SEMANTIC, "circular references not allowed", refCycle + "->" + exprName );
		
		visited[ ctx.exprIndex[exprName] ] = true;
		stack.push_back( exprName );
		
		StringList& references = ctx.q.exprs[ ctx.exprIndex[exprName] ]->references;
		for ( unsigned i = 0 ; i < references.size() ; ++i )
			visit( stack, references[i] );
		
		stack.pop_back();
	}
	
	Context& ctx;
	std::vector< bool > visited;
};


namespace stmt {

const std::string NamedExpr::genprmPrefix = "prm__";

void NamedExpr::analyze( IContext& ctx, int tblpos )
{
	if ( !plan )
		return;
	
	if ( plan->nodeType == Node::NODE_STMT ) {
		stmt::Statement * stmt = plan->cast<stmt::Statement>();
		
		if ( stmt->analyzed )
			return;
		
		if ( this->references.size() )
			throw err::Error( err::Error::SEMANTIC, "REFERENCING clause not allowed in SQL expression", this->name );
		
		stmt->analyze( ctx, tblpos );
		
		if ( this->exprType == TBL_SQL ) {
			if ( this->signature.size() != stmt->inferredSignature.size() )
				throw err::Error( err::Error::SEMANTIC, "named table definition and its signature must have the same number of columns", this->name );
			
			if (datastore == "") {
				for ( unsigned i = 0 ; i < this->signature.size() ; ++i ) {
					if ( !is_convertible( stmt->inferredSignature[i].datatype, this->signature[i].datatype ) )
						throw err::Error( err::Error::SEMANTIC, "cannot convert column to " + type_to_string(this->signature[i].datatype) + " to match the named table signature", this->name + "." + this->signature[i].name );
				}
			}
		} else if ( this->exprType == ACT_SQL ) {
			if (datastore == "")
				throw err::Error( err::Error::SEMANTIC, "data manipulation allowed only in data stores", this->name );
		}
	} else {
	
		for ( unsigned i = 0 ; i < this->references.size() ; ++i ) {
			for ( unsigned j = 0 ; j < i ; ++j )
				if ( this->references[i] == this->references[j] )
					throw err::Error( err::Error::SEMANTIC, "REFERENCING clause contains duplicates", this->name );
			
			if ( !ctx.disableReferenceAnalysis() ) { // TODO: reconsider this once we have the catalog working
				unsigned calltblpos;
				if ( !ctx.findTable( calltblpos, this->references[i] ) )
					throw err::Error( err::Error::SEMANTIC, "referenced table not found", this->references[i] );
				
				ctx.addReference( tblpos, calltblpos, IContext::refAsTable, false );
			}
		}
	}
}

void NamedExpr::setRefFlags( const std::function< bool (int) >& validateReferrer )
{
	for ( auto it = referrers.begin() ; it != referrers.end() ; ++it ) {
		for ( unsigned i = 0 ; i < it->second.size() ; ++i ) {
			if ( validateReferrer( it->second[i] ) ) {
				if ( this->refFlags )
					this->refFlags |= IContext::refMultiple;
				this->refFlags |= it->first;
			}
		}
	}
}

NodePtr NamedExpr::build()
{
	if ( !plan )
		return NodePtr();
	
	qep::SubPlan * s = new qep::SubPlan;
	NodePtr node( s );
	
	s->name = name;
	s->params = params;
	s->refFlags = refFlags;
	
	if ( plan->nodeType == Node::NODE_STMT ) {
		stmt::Statement * stmt = plan->cast<stmt::Statement>();
		
		if (datastore == "") {
			s->plan = stmt->build();
			s->signature = this->signature;
		} else {
			qep::Transform * t = new qep::Transform( stmt->build() );
			t->datastore = this->datastore;
			t->params = this->params;
			t->signature = this->signature;
			t->references = this->references;
			s->plan = NodePtr(t);
		}
	} else
		s->plan = plan;
	
	return node;
}

bool NamedExpr::pushdown( NodePtr operation, NodePtr call )
{
	if ( this->refFlags & IContext::refMultiple )
		return false;
	
	qep::Select * s = operation->cast<qep::Select>();
	if ( !s )
		return false;
	
	if ( this->exprType == TBL_NATIVE || this->exprType == TBL_PYTHON )
		return tryNativePushdown( operation );
	
	if ( this->exprType != TBL_SQL )
		return false;
	
	stmt::Statement * stmt = this->plan->cast<stmt::Statement>();
	if ( !stmt )
		return false;
	
	NodeList pushdownResult;
	RefMap refmap;
	NodePtr duploper = s->duplicate( refmap );
	duploper->cast<qep::Select>()->extref = this->datastore != "";
	
	ParamPropagator paramPropagator( refmap, *this );
	if ( s->parameterized() && call ) {
		paramPropagator.prepare();
	}
	
	bool r = stmt->pushdown( duploper, pushdownResult );
	
#ifdef USE_LATEST
	if ( r && this->datastore != "" && this->schema )
		r = json::validate( this->plan->to_json(), this->schema );
#endif
	
	if ( r ) {
		merge_lists( this->references, s->references );
		
		if ( s->bindJoinOuterTable != "" )
			this->references.push_back( s->bindJoinOuterTable );
	
		if ( s->parameterized() && call ) {
			if ( paramPropagator.hasUntypedParams() )
				r = false;
			else
				paramPropagator.propagate( call );
		}
	}
	
	if ( !r ) {
		for ( unsigned i = 0 ; i < pushdownResult.size() ; ++i ) {
			qep::Select * s = pushdownResult[i]->cast<qep::Select>();
			s->filter.reset( new expr::Const(true) );
		}
	}
	
	return r;
}

bool NamedExpr::tryNativePushdown( NodePtr operation )
{
	if ( this->joinedon.size() < 2 )
		return false;
	
	qep::Select * s = operation->cast<qep::Select>();
	if ( !s )
		return false;
	
	if ( s->parameterized() )
		return false;
	
	expr::Function * in = s->filter->cast<expr::Function>();
	if ( !in || in->function != "IN" )
		return false;
	
	if ( this->joinedon.size() != s->bindJoinOuterKeys.size() + 1 )
		return false;
	
	NodeList outerKeys;
	for ( unsigned i = 0 ; i < this->joinedon.size() - 1 ; ++i ) {
		bool found = false;
		for ( unsigned j = 0 ; !found && j < s->bindJoinOuterKeys.size() ; ++j ) {
			expr::AttributeRef * a = in->operands[j]->cast<expr::AttributeRef>();
			if ( !a )
				return false;
			if ( a->colref[0] == this->joinedon[i] ) {
				outerKeys.push_back( s->bindJoinOuterKeys[j] );
				found = true;
			}
		}
		if ( !found )
			return false;
	}
	
	s->bindJoinOuterKeys = outerKeys;
	
	return true;
}

std::string NamedExpr::generateParamName( const std::string& tryName, StringList& generatedNames )
{
	std::string result = tryName;
	if ( result.length() && result[0] >= '0' && result[0] <='9' )
		result = "";
	
	while ( result == "" || paramIndex.find(result) != paramIndex.end() || in_list( result, generatedNames ) )
		result = genprmPrefix + to_string(++genprmCount);
	
	generatedNames.push_back( result );
	
	return result;
}

static NodePtr analyzeDDL( stmt::DDL& ddl, Context& ctx )
{
	if ( ddl.type == DDL::CREATE ) {
		unsigned tblpos;
		if ( !ctx.findTable( tblpos, ddl.name ) )
			throw err::Error( err::Error::SEMANTIC, "named expression does not exist", ddl.name );
		
		ctx.addReference( -1, tblpos, IContext::refAsTable, true );
		
		stmt::NamedExpr& n = *ctx.q.exprs[tblpos];
		
		qep::Create * q = new qep::Create;
		q->name = ddl.name;
		q->signature = n.signature;
		q->params = n.params;
		q->references = n.references;
		q->joinedon = n.joinedon;
		q->datastore = n.datastore;
		return NodePtr( q );
		
	} else if ( ddl.type == DDL::DROP ) {
		qep::Drop * q = new qep::Drop;
		q->name = ddl.name;
		return NodePtr( q );
	}
	
	return NodePtr();
}

static void updateSignature( NamedExpr& e, qep::SubPlan& s )
{
	s.params = e.params;
	qep::Transform * t = s.plan->cast<qep::Transform>();
	if ( t ) {
		t->params = e.params;
		t->references = e.references;
	}
	
	// signature of bind-join generated named tables is inferred at build time
	if ( e.plan->is<qep::Project>() && s.signature.size() != e.signature.size() )
		s.signature = e.signature;
}

NodePtr Query::build( CallbackPtr callback )
{
	try {
		Context ctx( *this );
		
// analyze
		if ( plan->nodeType == NODE_STMT )
			plan->cast<stmt::Statement>()->analyze( ctx, -1 );
		
		else {
			stmt::DDL * ddl = plan->cast<stmt::DDL>();
			if ( ddl )
				plan = analyzeDDL( *ddl, ctx );
		}
		
		for ( unsigned i = 0 ; i < exprs.size() ; ++i )
			if ( !exprs[i]->internal )
				exprs[i]->analyze( ctx, i );
		
		DependencyGraph depgraph( ctx );
		if ( !ctx.disableReferenceAnalysis() )
			depgraph.validate();
		
		for ( unsigned i = 0 ; i < exprs.size() ; ++i )
			exprs[i]->setRefFlags( [&depgraph](int tblpos) { return tblpos < 0 || depgraph.isVisited( (unsigned)tblpos ); } );
		
		if ( callback )
			callback->report_event( "analyze" );
		
// optimize
		processPushdownCandidates();
		
		if ( callback )
			callback->report_event( "optimize" );
		
// build
		qep::QEP * q = new qep::QEP;
		NodePtr node( q );
		
		if ( plan->nodeType == NODE_STMT )
			q->plan = plan->cast<stmt::Statement>()->build();
		else
			q->plan = plan;
		
		for ( unsigned i = 0 ; i < exprs.size() ; ++i ) {
			if ( !exprs[i]->internal && exprs[i]->refFlags ) {
				NodePtr subnode = exprs[i]->build();
				q->subs.push_back( subnode );
			}
		}
		
		// update all signatures as they might have changed as a result of pushdowns of parameterized bind-join predicates
		for ( unsigned i = 0 ; i < q->subs.size() ; ++i ) {
			qep::SubPlan * s = q->subs[i]->cast<qep::SubPlan>();
			if ( s ) {
				NamedExprPtr e = this->exprs[ this->exprIndex[s->name] ];
				updateSignature( *e, *s );
			}
		}
		
		q->compact();
		
		return node;
		
	} catch( const err::Error& e ) {
		return NodePtr( new err::Error(e) );
	}
}

void Query::processPushdownCandidates()
{
	while ( !this->pushdownCandidates.empty() ) {
		PushdownCandidate pc = this->pushdownCandidates.front();
		this->pushdownCandidates.pop();
		if ( this->exprs[pc.tblpos]->pushdown( pc.operation, pc.call ) ) {
			qep::Select * s = pc.operation->cast<qep::Select>();
			if ( s )
				s->filter.reset( new expr::Const(true) );
		}
	}
}

static NodePtr mergeFromClause( NodeList& fromList )
{
	NodePtr curr;
	for ( unsigned i = 0 ; i < fromList.size() ; ++i ) {
		if ( fromList[i] ) {
			if ( !curr )
				curr = fromList[i];
			else {
				qep::Join* j = new qep::Join( qep::Join::CROSS, curr, fromList[i] );
				curr = NodePtr( j );
				j->mergeRefs();
			}
		}
	}
	return curr;
}

static void splitCondition( NodeList& conditionList, NodePtr condition )
{
	expr::Function * f = condition->cast<expr::Function>();
	if ( f && f->function == "AND" ) {
		splitCondition( conditionList, f->operands[0] );
		splitCondition( conditionList, f->operands[1] );
	} else {
		qep::Select * s = new qep::Select( NodePtr() );
		s->filter = condition;
		conditionList.push_back( NodePtr(s) );
	}
}

static NodePtr setOperand( NodePtr operation, NodePtr operand )
{
	qep::Operator * o = operation->cast<qep::Operator>();
	o->operands[0] = operand;
	return operation;
}

static bool checkOrderPos( expr::Expression * e, unsigned numColumns, int& pos )
{
	if ( e->exprType == expr::Expression::CONST ) {
		if ( e->datatype != TYPE_INT )
			throw err::Error( err::Error::SEMANTIC, "non-integer constant in ORDER BY", e->to_sql() );
		
		pos = atoi( e->cast<expr::Const>()->value.c_str() );
		if ( pos < 1 || pos > numColumns )
			throw err::Error( err::Error::SEMANTIC, "ORDER BY position is not in select list", e->to_sql() );
		
		return true;
	}
	return false;
}

static void analyzeSimpleExpr( NodePtr& expr, IContext& p_ctx, int tblpos )
{
	expr::Expression *e = expr->cast<expr::Expression>();
	if ( !e )
		return;
	
	AggrMap aggrMap;
	RefMap refmap;
	StringList relrefs;
	expr::Expression::Context exprctx( p_ctx, refmap, aggrMap, relrefs, tblpos, false );
	e->analyze( exprctx, expr );
}

static void processProjection( qep::Project * n, ContextPtr ctx, NodeList& selectList, AggrMap& aggrMap, int tblpos, const StringList& relrefs )
{
	for ( unsigned i = 0 ; i < selectList.size() ; ++i ) {
		expr::AttributeRef * a = selectList[i]->cast<expr::AttributeRef>();
		if ( a && a->colref[0] == "*" ) {
			if ( ctx->hasExtrefs(tblpos) || a->colref.size() > 2 )
				throw err::Error( err::Error::SEMANTIC, "invalid use of *", a->to_sql() );
			NodeList expanded = a->colref.size() == 2 ? ctx->expandColumns( a->colref[1] ) : ctx->expandColumns( relrefs );
			n->columns.insert( n->columns.end(), expanded.begin(), expanded.end() );
		} else
			n->columns.push_back( selectList[i] );
	}
	
	for ( unsigned i = 0 ; i < n->columns.size() ; ++i ) {
		expr::Expression *e = n->columns[i]->cast<expr::Expression>();
		
		RefMap colRefMap;
		expr::Expression::Context exprctx( *ctx, colRefMap, aggrMap, relrefs, tblpos, true );
		e->analyze( exprctx, n->columns[i] );
		
		if ( !e->hasAggregates )
			aggrMap.addExpression( n->columns[i] );
		
		if ( e->parameterized() ) {
			n->hasParameters = true;
		}
		
		n->refmap.merge( colRefMap );
	}
}

static NodePtr insertProjectAll( NodePtr root, ContextPtr ctx, int tblpos, const StringList& relrefs )
{
	qep::Project * n = new qep::Project( NodePtr() );
	NodePtr proj( n );
	n->distinct = false;
	n->extref = false;
	
	NodeList selectAll;
	selectAll.push_back( NodePtr( new expr::AttributeRef("*") ) );
	AggrMap aggrMapDummy;
	
	processProjection( n, ctx, selectAll, aggrMapDummy, tblpos, relrefs );
	return setOperand( proj, root );
}

json::Object Select::to_json() const
{
	if ( !analyzed )
		return json::Object();
	return analyzedPlan->to_json();
}

void Select::analyze( IContext& p_ctx, int tblpos )
{
	if ( this->analyzed )
		return;
	
	this->ctx.reset( new Context( (Context&) p_ctx ) );
	
	StringList relrefs;
	NodePtr root = processFromWhere( tblpos, relrefs );
	
	NodePtr projection = createTopProjection( tblpos, relrefs );
	
	NodeList havingList;
	processFilterClause( havingClause, havingList, tblpos, relrefs, true );
	
	NodePtr sorting = createSorting( tblpos, relrefs, projection->cast<qep::Project>()->columns );
	
	NodePtr aggregation = createAggregation( tblpos, relrefs );
	if ( aggregation ) {
		if ( this->hasCountAll && !ctx->hasExtrefs(tblpos) ) {
			root = insertProjectAll( root, ctx, tblpos, relrefs );
		}
		
		root = setOperand( aggregation, root );
	}
	
	root = processFilterList( root, havingList );
	if ( aggregation ) {
		qep::Select * s = root->cast<qep::Select>();
		if ( s )
			s->mergeWithOperand();
	}
	
	if ( sorting )
		root = setOperand( sorting, root );
	
	if ( this->limit )
		analyzeSimpleExpr( this->limit, p_ctx, tblpos );
	
	this->analyzedPlan = setOperand( projection, root );
	this->analyzed = true;
}

NodePtr Select::build()
{
	if ( aggrMap.aggrOperation )
		aggrMap.aggrOperation->cast<qep::Operator>()->applyRefMap( RefMap(), aggrMap.aggrOperation );
	else
		this->analyzedPlan->cast<qep::Operator>()->applyRefMap( RefMap(), this->analyzedPlan );
	
	if ( this->limit )
		this->analyzedPlan = NodePtr( new qep::Limit( this->analyzedPlan, this->limit ) );
	
	return this->analyzedPlan;
}

bool Select::pushdown( NodePtr operation, NodeList& result )
{
	if ( limit )
		return false;
	
	qep::Operator * o = this->analyzedPlan->cast<qep::Operator>();
	return o->pushdown( *this->ctx, operation, this->analyzedPlan, result );
}

NodePtr Select::processFromWhere( int tblpos, StringList& relrefs )
{
	NodeList fromList = this->fromList;
	
	Map< std::string, unsigned > relmap;
	
	for ( unsigned i = 0 ; i < fromList.size() ; ++i ) {
		qep::Operator * o = fromList[i]->cast<qep::Operator>();
		o->applyCatalog( *ctx, tblpos );
		
		if ( o->parameterized() )
			this->hasParameters = true;
		
		relrefs.insert( relrefs.end(), o->relrefs.begin(), o->relrefs.end() );
		for ( unsigned j = 0 ; j < o->relrefs.size() ; ++j )
			relmap[ o->relrefs[j] ] = i;
	}
	
	NodeList whereList;
	processFilterClause( whereClause, whereList, tblpos, relrefs, false );
	
	for ( unsigned i = 0 ; i < whereList.size() ; ++i ) {
		qep::Select * s = whereList[i]->cast<qep::Select>();
		
		if ( s->equijoinCondition() ) {
			unsigned lhsIndex = relmap[ s->relrefs[0] ];
			unsigned rhsIndex = relmap[ s->relrefs[1] ];
			
			if ( lhsIndex > rhsIndex )
				swap_int( lhsIndex, rhsIndex );
			
			if ( lhsIndex == rhsIndex ) {
				qep::Operator * o = fromList[lhsIndex]->cast<qep::Operator>();
				NodeList pushdownResult;
				if ( o->pushdown( *ctx, whereList[i], fromList[lhsIndex], pushdownResult ) )
					whereList[i].reset();
				
			} else {
				qep::Join* j = new qep::Join( qep::Join::INNER, fromList[lhsIndex], fromList[rhsIndex] );
				fromList[lhsIndex] = NodePtr( j );
				
				j->condition = s->filter;
				j->refmap = s->refmap;
				j->mergeRefs();
				
				qep::Operator * rhs = fromList[rhsIndex]->cast<qep::Operator>();
				for ( unsigned j = 0 ; j < rhs->relrefs.size() ; ++j )
					relmap[ rhs->relrefs[j] ] = lhsIndex;
				
				fromList[rhsIndex].reset();
				whereList[i].reset();
			}
		}
	}
	
	NodePtr root = mergeFromClause( fromList );
	return processFilterList( root, whereList );
}

void Select::processFilterClause( NodePtr filterClause, NodeList& filterList, int tblpos, const StringList& relrefs, bool allowAggregates )
{
	if ( filterClause ) {
		splitCondition( filterList, filterClause );
		
		for ( unsigned i = 0 ; i < filterList.size() ; ++i ) {
			qep::Select * s = filterList[i]->cast<qep::Select>();
			s->extref = ctx->hasExtrefs(tblpos);
			
			expr::Expression *e = s->filter->cast<expr::Expression>();
			expr::Expression::Context exprctx( *ctx, s->refmap, aggrMap, relrefs, tblpos, allowAggregates );
			exprctx.selectNode = filterList[i];
			e->analyze( exprctx, s->filter );
			
			if ( e->parameterized() ) {
				this->hasParameters = true;
				s->hasParameters = true;
			}
			
			s->relrefs = s->refmap.extractRelrefs();
			
			if ( !is_convertible( e->datatype, TYPE_BOOL ) )
				throw err::Error( err::Error::SEMANTIC, "condition must be convertible to boolean", e->to_sql() );
			
			if ( allowAggregates && !e->hasAggregates )
				aggrMap.addExpression( s->filter );
		}
	}
}

NodePtr Select::processFilterList( NodePtr operand, NodeList& filterList )
{
	NodePtr curr = operand;
	for ( unsigned i = 0 ; i < filterList.size() ; ++i ) {
		if ( filterList[i] ) {
			qep::Select * s = filterList[i]->cast<qep::Select>();
			s->conservativePushdown = true;
			
			NodeList pushdownResult;
			if ( curr && curr->cast<qep::Operator>()->pushdown( *ctx, filterList[i], curr, pushdownResult ) )
				;
			else {
				s->operands[0] = curr;
				curr = filterList[i];
			}
		}
	}
	return curr;
}

NodePtr Select::createSorting( int tblpos, const StringList& relrefs, const NodeList& projColumns )
{
	if ( orderList.size() == 0 )
		return NodePtr();
	
	qep::Sort * n = new qep::Sort( NodePtr() );
	NodePtr curr( n );
	n->columns = orderList;
	n->extref = ctx->hasExtrefs(tblpos);
	
	for ( unsigned i = 0 ; i < n->columns.size() ; ++i ) {
		expr::Expression *e = n->columns[i]->cast<expr::Expression>();
		n->colOrders.push_back( e->order != expr::Expression::ORDER_DESC );
		
		int pos;
		if ( checkOrderPos( e, this->inferredSignature.size(), pos ) ) {
			n->columns[i] = projColumns[pos-1];
			e = n->columns[i]->cast<expr::Expression>();
		}
		
		RefMap colRefMap;
		expr::Expression::Context exprctx( *ctx, colRefMap, aggrMap, relrefs, tblpos, true );
		e->analyze( exprctx, n->columns[i] );
		
		if ( !e->hasAggregates )
			aggrMap.addExpression( n->columns[i] );
		
		if ( e->parameterized() )
			this->hasParameters = true;
		
		n->refmap.merge( colRefMap );
	}
	
	return curr;
}

NodePtr Select::createAggregation( int tblpos, const StringList& relrefs )
{
	if ( groupList.size() == 0 && !aggrMap.hasAggregates() )
		return NodePtr();
	
	qep::Aggregate * n = new qep::Aggregate( NodePtr() );
	NodePtr curr( n );
	n->extref = ctx->hasExtrefs(tblpos);
	
	if ( this->groupList.size() > 0 ) {
		n->groupby = groupList;
		
		for ( unsigned i = 0 ; i < n->groupby.size() ; ++i ) {
			expr::Expression *e = n->groupby[i]->cast<expr::Expression>();
			
			RefMap colRefMap;
			expr::Expression::Context exprctx( *ctx, colRefMap, aggrMap, relrefs, tblpos, false );
			e->analyze( exprctx, n->groupby[i] );
			
			n->refmap.merge( colRefMap );
		}
	}
	
	aggrMap.aggrOperation = curr;
	
	aggrMap.validate( ctx->hasExtrefs(tblpos) );
	
	for ( unsigned i = 0 ; i < n->aggregates.size() ; ++i ) {
		expr::Function *f = n->aggregates[i]->cast<expr::Function>();
		
		if ( f->operands.size() > 0 ) {
			expr::Expression *e = f->operands[0]->cast<expr::Expression>();
			
			 // analyze() is invoked here for the second time, only to fill the RefMap of the Aggregate
			RefMap colRefMap;
			expr::Expression::Context exprctx( *ctx, colRefMap, aggrMap, relrefs, tblpos, false );
			e->analyze( exprctx, f->operands[0] );
			
			n->refmap.merge( colRefMap );
			
		} else {
			if ( f->function == "count" )
				this->hasCountAll = true;
		}
	}
	
	return aggrMap.aggrOperation;
}

NodePtr Select::createTopProjection( int tblpos, const StringList& relrefs )
{
	qep::Project * n = new qep::Project( NodePtr() );
	NodePtr curr( n );
	n->distinct = this->distinct;
	n->extref = ctx->hasExtrefs(tblpos);
	
	processProjection( n, ctx, selectList, aggrMap, tblpos, relrefs );
	if ( n->hasParameters )
		this->hasParameters = true;
	
	this->inferredSignature = n->inferSignature();
	
	return curr;
}

void Union::analyze( IContext& p_ctx, int tblpos )
{
	if ( this->analyzed )
		return;
	
	stmt::Statement * lhsStmt = lhs->cast<stmt::Statement>();
	stmt::Statement * rhsStmt = rhs->cast<stmt::Statement>();
	
	lhsStmt->analyze( p_ctx, tblpos );
	rhsStmt->analyze( p_ctx, tblpos );
	
	this->hasParameters = lhsStmt->parameterized() || rhsStmt->parameterized();
	
	if ( lhsStmt->inferredSignature.size() != rhsStmt->inferredSignature.size() )
		throw err::Error( err::Error::SEMANTIC, "each UNION query must have the same number of columns", "" );
	
	for ( unsigned i = 0 ; i < lhsStmt->inferredSignature.size() ; ++i ) {
		ParamDef lhs = lhsStmt->inferredSignature[i];
		ParamDef rhs = rhsStmt->inferredSignature[i];
		
		DataType resultType = get_result_type( lhs.datatype, rhs.datatype );
		if ( resultType == TYPE_MAX )
			throw err::Error( err::Error::SEMANTIC, "cannot combine " + type_to_string(lhs.datatype) + " and " + type_to_string(rhs.datatype) + " in a UNION", "" );
		
		std::string resultName = lhs.name == "" ? rhs.name : lhs.name;
		ParamDef col = { resultName, resultType };
		this->inferredSignature.push_back( col );
	}
	
	this->sorting = createSorting( p_ctx.hasExtrefs( tblpos ) );
	
	if ( this->limit )
		analyzeSimpleExpr( this->limit, p_ctx, tblpos );

	this->analyzed = true;
}

NodePtr Union::build()
{
	NodePtr root( new qep::Union(
	                  lhs->cast<stmt::Statement>()->build(),
	                  rhs->cast<stmt::Statement>()->build(),
	                  distinct
	) );
	
	if ( this->sorting ) {
		qep::Sort * s = this->sorting->cast<qep::Sort>();
		s->operands[0] = root;
		root = this->sorting;
	}
	
	if ( this->limit )
		root = NodePtr( new qep::Limit( root, this->limit ) );
	
	return root;
}

bool Union::pushdown( NodePtr operation, NodeList& result )
{
	if ( limit )
		return false;
	
	qep::Select * s = operation->cast<qep::Select>();
	if ( !s )
		return false;
	
	RefMap rm;
	NodePtr duploper = s->duplicate();
	
	return lhs->cast<stmt::Statement>()->pushdown( operation, result )
	    && rhs->cast<stmt::Statement>()->pushdown( duploper, result );
}

NodePtr Union::createSorting( bool extref )
{
	if ( orderList.size() == 0 )
		return NodePtr();
	
	qep::Sort * n = new qep::Sort( NodePtr() );
	NodePtr curr( n );
	n->columns = orderList;
	
	for ( unsigned i = 0 ; i < n->columns.size() ; ++i ) {
		expr::Expression *e = n->columns[i]->cast<expr::Expression>();
		n->colOrders.push_back( e->order != expr::Expression::ORDER_DESC );
		
		if ( !extref ) {
			int pos;
			if ( checkOrderPos( e, this->inferredSignature.size(), pos ) ) {
				expr::AttributeRef * a = new expr::AttributeRef;
				a->columnIndex = pos - 1;
				a->operandIndex = -1;
				n->columns[i].reset( a );
			} else
				throw err::Error( err::Error::SEMANTIC, "ORDER BY clause of a SELECT UNION statement only supports column position numbers", e->to_sql() );
		}
	}
	
	return curr;
}

void Insert::analyze( IContext& ctx, int tblpos )
{
	if ( this->analyzed )
		return;
	
	ctx.createSubPlan( this->source, tblpos, true, false );
	this->target->cast<stmt::Statement>()->analyze( ctx, tblpos );
	
	this->analyzed = true;
}

NodePtr Insert::build()
{
	return NodePtr( new qep::Insert( 
			source->cast<stmt::Statement>()->build(),
			target->cast<stmt::Statement>()->build()
	) );
}

bool Insert::pushdown( NodePtr operation, NodeList& result )
{
	return false;
}

void Update::analyze( IContext& ctx, int tblpos )
{
	if ( this->analyzed )
		return;
	
	ctx.createSubPlan( this->source, tblpos, true, false );
	this->target->cast<stmt::Statement>()->analyze( ctx, tblpos );
	
	this->analyzed = true;
}

NodePtr Update::build()
{
	return NodePtr( new qep::Update( 
			source->cast<stmt::Statement>()->build(),
			target->cast<stmt::Statement>()->build()
	) );
}

bool Update::pushdown( NodePtr operation, NodeList& result )
{
	return false;
}

void Delete::analyze( IContext& ctx, int tblpos )
{
	if ( this->analyzed )
		return;
	
	this->target->cast<stmt::Statement>()->analyze( ctx, tblpos );
	
	this->analyzed = true;
}

NodePtr Delete::build()
{
	return NodePtr( new qep::Delete( 
			target->cast<stmt::Statement>()->build()
	) );
}

bool Delete::pushdown( NodePtr operation, NodeList& result )
{
	return false;
}

void Execute::analyze( IContext& ctx, int tblpos )
{
	if ( this->analyzed )
		return;
	
	for ( unsigned i = 0 ; i < this->operands.size() ; ++i )
		this->operands[i]->cast<qep::Operator>()->applyCatalog( ctx, tblpos );
	
	this->analyzed = true;
}

NodePtr Execute::build()
{
	for ( unsigned i = 0 ; i < this->operands.size() ; ++i )
		this->operands[i]->cast<qep::Operator>()->applyRefMap( RefMap(), this->operands[i] );
	
	return NodePtr( new qep::Execute( this->operands ) );
}

bool Execute::pushdown( NodePtr operation, NodeList& result )
{
	return false;
}

} // namespace stmt

} // namespace mdbql
