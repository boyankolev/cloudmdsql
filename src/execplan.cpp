
/*=============================================================================
  Copyright (c) 2016, INRIA, France

  Distributed under the MIT License (See accompanying file LICENSE).
  
  The research leading to this code has been partially funded by the 
  European Commission under FP7 programme project #611068.
=============================================================================*/

#include <algorithm>

#include "execplan.hpp"
#include "expression.hpp"
#include "statement.hpp"
#include "utils.hpp"
#include "error.hpp"

namespace mdbql {

namespace qep {

static json::Object types_to_json( const std::vector<ParamDef>& params )
{
	json::Object a = json::Array();
	for ( unsigned i = 0 ; i < params.size() ; ++i )
		a->add( type_to_string(params[i].datatype) );
	return a;
}

static json::Object names_to_json( const std::vector<ParamDef>& params )
{
	json::Object a = json::Array();
	for ( unsigned i = 0 ; i < params.size() ; ++i ) {
		json::Object aa = json::Array()->slim();
		if ( params[i].path.size() == 0 )
			aa->add( params[i].name );
		else {
			for ( unsigned j = 0 ; j < params[i].path.size() ; ++j )
				aa->add( params[i].path[j] );
		}
		a->add( aa );
	}
	return a;
}

static json::Object params_to_json( const std::vector<ParamDef>& params )
{
	json::Object a = json::Array();
	for ( unsigned i = 0 ; i < params.size() ; ++i ) {
		json::Object c = json::JSON()->slim()
			->add( "name", params[i].name )
			->add( "datatype", type_to_string(params[i].datatype) );
		a->add( c );
	}
	return a;
}

static json::Object exprs_alias_to_json( const NodeList& exprs )
{
	json::Object a = json::Array();
	for ( unsigned i = 0 ; i < exprs.size() ; ++i ) {
		expr::Expression * e = exprs[i]->cast<expr::Expression>();
		a->add(
			json::JSON()
				->add( "value", e->to_json() )
				->addIf( e->alias != "", "name", e->alias )
		);
	}
	return a;
}

void QEP::compact()
{
		qep::Operator * o = this->plan->cast<qep::Operator>();
		if ( o )
			o->compact( this->plan );
		
		for ( unsigned i = 0 ; i < this->subs.size() ; ++i ) {
			qep::SubPlan * s = this->subs[i]->cast<qep::SubPlan>();
			if ( s ) {
				qep::Operator * o = s->plan->cast<qep::Operator>();
				if ( o )
					o->compact( s->plan );
			}
		}
}

json::Object QEP::to_json() const
{
	return json::JSON()
		->add( "status", "OK" )
		->addIf( subs.size(), "sub", json::ArrayO(subs) )
		->add( "plan", plan->to_json() );
}

json::Object SubPlan::to_json() const
{
	qep::Operator::OperType subType = plan->cast<qep::Operator>()->operType;
	return json::JSON()
		->add( "name", name )
		->addIf( params.size() && subType != qep::Operator::TRANSFORM && subType != qep::Operator::NATIVE && subType != qep::Operator::PYTHON,
				 "params", params_to_json(params) )
		->addIf( signature.size(), "signature", types_to_json(signature)->slim() )
		->add( "plan", plan->to_json() )
		->addIf( refFlags & IContext::refAsScalar, "scalar", "true" );
}

json::Object Operator::to_json() const
{
	return json::JSON()
		->add( "op", operTypeNames[operType] )
		->addIf( operands.size() && operands[0], "operands", json::ArrayO(operands) );
}

void Operator::applyCatalog( IContext& ctx, int tblpos )
{
	for ( unsigned i = 0 ; i < operands.size() ; ++i ) {
		Operator* o = operands[i]->cast<Operator>();
		if ( o )
			o->applyCatalog( ctx, tblpos );
	}
	
	mergeRefs();
}

void Operator::applyRefMap( RefMap refmap, NodePtr& holder, int operandIndex )
{
}

bool Operator::pushdown( IContext& ctx, NodePtr operation, NodePtr& holder, NodeList& result )
{
	qep::Select * s = operation->cast<qep::Select>();
	if ( !s )
		return false;
	
	merge_lists( s->relrefs, this->relrefs );
	s->operands[0] = holder;
	holder = operation;
	result.push_back( operation );
	return true;
}

void Operator::compact( NodePtr& holder )
{
	for ( unsigned i = 0 ; i < operands.size() ; ++i ) {
		Operator* o = operands[i]->cast<Operator>();
		if ( o )
			o->compact( operands[i] );
	}
}

void Operator::treeRefMap( RefMap& refmap )
{
	refmap.merge( this->refmap );
	
	for ( unsigned i = 0 ; i < operands.size() ; ++i ) {
		
		if ( operands[i]->nodeType == NODE_OPER ) {
			operands[i]->cast<qep::Operator>()->treeRefMap( refmap );
			
		} else if ( operands[i]->nodeType == NODE_STMT ) {
			stmt::Select * s = operands[i]->cast<stmt::Select>();
			if ( s && s->getPlan() )
				s->getPlan()->cast<qep::Operator>()->treeRefMap( refmap );
		}
	}
}

void Operator::mergeRefs()
{
	for ( unsigned i = 0 ; i < operands.size() ; ++i ) {
		Operator* o = operands[i]->cast<Operator>();
		
		if ( o->extref )
			this->extref = true;
		
		this->relrefs.insert( this->relrefs.end(), o->relrefs.begin(), o->relrefs.end() );
	}
}

json::Object Project::to_json() const
{
	json::Object a = json::Array();
	for ( unsigned i = 0 ; i < columns.size() ; ++i ) {
		json::Object c = json::JSON()->add( "value", columns[i]->to_json() );
		if ( i < colNames.size() && colNames[i] != "" )
			c->add( "name", colNames[i] );
		a->add( c );
	}
	return Operator::to_json()->add("columns", a )->add("distinct", distinct ? "true" : "false" );
}

void Project::applyRefMap( RefMap refmap, NodePtr& holder, int operandIndex )
{
	refmap.merge( this->refmap );
	if ( operands[0] ) {
		qep::Operator * o = operands[0]->cast<qep::Operator>();
		o->applyRefMap( refmap, operands[0], operandIndex );
		
		mergeWithOperand();
	}
}

bool Project::pushdown( IContext& ctx, NodePtr operation, NodePtr& holder, NodeList& result )
{
	qep::Select * s = operation->cast<qep::Select>();
	if ( !s )
		return false;
	
	if ( operands[0] ) {
		if ( !s->conservativePushdown ) {
			bool r = s->filter->cast<expr::Expression>()->substitute( this->columns, s->filter, s->refmap, s->extref );
			if ( !r )
				return false;
			
			s->relrefs = s->refmap.extractRelrefs();
		}
		
		qep::Operator * o = operands[0]->cast<qep::Operator>();
		return o->pushdown( ctx, operation, operands[0], result );
	}
	
	return false;
}

void Project::compact( NodePtr& holder )
{
	Operator::compact( holder );
	mergeWithOperand();
}

void Project::mergeWithOperand()
{
	if ( this->operands[0] && !this->extref ) {
		qep::Project * that = this->operands[0]->cast<qep::Project>();
		if ( that && !that->distinct ) {
			RefMap dummyRefMap;
			for ( unsigned i = 0 ; i < this->columns.size() ; ++i )
				this->columns[i]->cast<expr::Expression>()->substitute( that->columns, this->columns[i], dummyRefMap, false );
			this->operands[0] = that->operands[0];
		}
	}
}

std::vector<ParamDef> Project::inferSignature()
{
	std::vector<ParamDef> signature( this->columns.size() );
	
	this->colNames.resize( this->columns.size() );
	
	for ( unsigned i = 0 ; i < this->columns.size() ; ++i ) {
		expr::Expression *e = this->columns[i]->cast<expr::Expression>();
		this->colNames[i] = e->alias;
		
		ParamDef col = { e->alias, e->datatype };
		signature[i] = col;
	}
	
	return signature;
}

json::Object Select::to_json() const
{
	return Operator::to_json()->add("filter", filter->to_json() );
}

void Select::applyRefMap( RefMap refmap, NodePtr& holder, int operandIndex )
{
	if ( this->filter  &&  !this->filter->cast<expr::Expression>()->equals( NodePtr( new expr::Const(true) ) ) )
		refmap.merge( this->refmap );
	
	if ( operands[0] ) {
		qep::Operator * o = operands[0]->cast<qep::Operator>();
		o->applyRefMap( refmap, operands[0], operandIndex );
		
		if ( this->filter->cast<expr::Expression>()->equals( NodePtr( new expr::Const(true) ) ) )
			holder = operands[0];
		else
			mergeWithOperand();
	}
}

bool Select::pushdown( IContext& ctx, NodePtr operation, NodePtr& holder, NodeList& result )
{
	if ( operation->cast<qep::Operator>()->operType != qep::Operator::SELECT )
		return false;
	
	if ( operands[0] ) {
		qep::Operator * o = operands[0]->cast<qep::Operator>();
		bool r = o->pushdown( ctx, operation, operands[0], result );
		if ( r && operation->parameterized() )
			this->hasParameters = true;
		return r;
	}
	
	return false;
}

void Select::compact( NodePtr& holder )
{
	Operator::compact( holder );
	if ( operands[0] ) {
		if ( this->filter->cast<expr::Expression>()->equals( NodePtr( new expr::Const(true) ) ) )
			holder = operands[0];
		else
			mergeWithOperand();
	}
}

NodePtr Select::duplicate( RefMap& refmap ) const
{
	Select * s = new Select( NodePtr() );
	NodePtr node( s );
	
	s->filter = this->filter->cast<expr::Expression>()->duplicate( refmap );
	s->hasParameters = this->hasParameters;
	
	s->bindJoinOuterTable = this->bindJoinOuterTable;
	
	return node;
}

NodePtr Select::duplicate() const
{
	RefMap refmap;
	NodePtr node = this->duplicate( refmap );
	Select * s = node->cast<Select>();
	s->refmap = refmap;
	return node;
}

void Select::mergeWithOperand()
{
	if ( operands[0] ) {
		qep::Select * that = operands[0]->cast<qep::Select>();
		if ( that ) {
			that->mergeWithOperand();
			this->filter = NodePtr( new expr::Operation("AND", this->filter, that->filter ) );
			this->operands[0] = that->operands[0];
		}
	}
}

bool Select::equijoinCondition()
{
	if ( this->relrefs.size() != 2 )
		return false;
	
	expr::Function * f = this->filter->cast<expr::Function>();
	if ( !f || f->function != "=" )
		return false;
	
	if ( !f->operands[0]->is<expr::AttributeRef>() || !f->operands[1]->is<expr::AttributeRef>() )
		return false;
	
	return true;
}

json::Object Aggregate::to_json() const
{
	return Operator::to_json()
		->addIf( groupby.size(), "groupby", exprs_alias_to_json(groupby) )
		->addIf( aggregates.size(), "aggregates", exprs_alias_to_json(aggregates) );
}

void Aggregate::applyRefMap( RefMap refmap, NodePtr& holder, int operandIndex )
{
	refmap.merge( this->refmap );
	if ( operands[0] ) {
		qep::Operator * o = operands[0]->cast<qep::Operator>();
		o->applyRefMap( refmap, operands[0] );
	}
}

bool Aggregate::pushdown( IContext& ctx, NodePtr operation, NodePtr& holder, NodeList& result )
{
	if ( !this->extref ) {
		qep::Select * s = operation->cast<qep::Select>();
		if ( s ) {
			expr::Expression * e = s->filter->cast<expr::Expression>();
			if ( e->hasAggregates || !e->substitute( this->groupby, s->filter, s->refmap, false ) )
				return false;
			
			if ( operands[0] ) {
				qep::Operator * o = operands[0]->cast<qep::Operator>();
				return o->pushdown( ctx, operation, operands[0], result );
			}
		}
	}

	return Operator::pushdown( ctx, operation, holder, result );
}

json::Object Sort::to_json() const
{
	json::Object a = json::Array();
	for ( unsigned i = 0 ; i < columns.size() ; ++i ) {
		json::Object c = json::JSON()->add( "column", columns[i]->to_json() );
		c->add( "order", colOrders[i] ? "asc" : "desc" );
		a->add( c );
	}
	return Operator::to_json()->add("columns", a );
}

void Sort::applyRefMap( RefMap refmap, NodePtr& holder, int operandIndex )
{
	refmap.merge( this->refmap );
	if ( operands[0] ) {
		qep::Operator * o = operands[0]->cast<qep::Operator>();
		o->applyRefMap( refmap, operands[0] );
	}
}

bool Sort::pushdown( IContext& ctx, NodePtr operation, NodePtr& holder, NodeList& result )
{
	if ( operation->cast<qep::Operator>()->operType != qep::Operator::SELECT )
		return false;
	
	if ( operands[0] ) {
		qep::Operator * o = operands[0]->cast<qep::Operator>();
		return o->pushdown( ctx, operation, operands[0], result );
	}
	
	return false;
}

json::Object Limit::to_json() const
{
#ifndef USE_LATEST
	expr::Const * c = limit->cast<expr::Const>();
	if ( c )
		return Operator::to_json()->add("limit", c->value );
#endif

	return Operator::to_json()->add("limit", limit->to_json() );
}

bool Limit::pushdown( IContext& ctx, NodePtr operation, NodePtr& holder, NodeList& result )
{
	return false;
}

json::Object Join::to_json() const
{
	json::Object o = Operator::to_json()
		->add( "type", joinTypeNames[joinType] );
	if (condition)
		o->add( "condition", condition->to_json() );
	o->addIf( result.size(), "result", json::ArrayO(result) );
	return o;
}

void Join::applyCatalog( IContext& ctx, int tblpos )
{
	Operator::applyCatalog( ctx, tblpos );
	
	if ( ctx.hasExtrefs( tblpos ) )
		this->extref = true;
	
	if ( this->condition ) {
		expr::Expression::Context exprctx( ctx, this->refmap, this->relrefs, tblpos );
		expr::Expression* e = this->condition->cast<expr::Expression>();
		e->analyze( exprctx, this->condition );
		if ( e->hasParameters )
			this->hasParameters = true;
	}
	processJoinMethod( ctx, tblpos );
}

void Join::applyRefMap( RefMap refmap, NodePtr& holder, int operandIndex )
{
	Operator* lhs = operands[0]->cast<Operator>();
	Operator* rhs = operands[1]->cast<Operator>();

	for ( unsigned i = 0 ; i < pushedFilters.size() ; ++i ) {
		qep::Select * s = pushedFilters[i]->cast<qep::Select>();
		if ( !s->filter->cast<expr::Expression>()->equals( NodePtr( new expr::Const(true) ) ) ) {
			this->condition.reset( new expr::Operation( "AND", this->condition, s->filter ) );
			this->refmap.merge( s->refmap );
		}
	}
	
	refmap.merge( this->refmap, true );
	refmap.project( this->result, operandIndex);
	
	if ( shallApplyBindJoin() ) {
		
		applyBindJoin( refmap );
		
	} else {
		
		RefMap lmap = refmap.filter( lhs->relrefs );
		RefMap rmap = refmap.filter( rhs->relrefs );
		
		lhs->applyRefMap( lmap, operands[0], 0 );
		rhs->applyRefMap( rmap, operands[1], 1 );
	}
}

bool Join::pushdown( IContext& ctx, NodePtr operation, NodePtr& holder, NodeList& result )
{
	qep::Select * s = operation->cast<qep::Select>();
	if ( !s || this->extref )
		return Operator::pushdown( ctx, operation, holder, result );
	
	qep::Operator * lhs = this->operands[0]->cast<qep::Operator>();
	qep::Operator * rhs = this->operands[1]->cast<qep::Operator>();
	
	if ( this->joinType == INNER ) {
		NodeList lhsKeys;
		NodeList rhsKeys;
		
		expr::Function * f = this->condition->cast<expr::Function>();
		if ( f && f->equijoinCondition( lhs->relrefs, rhs->relrefs, lhsKeys, rhsKeys ) ) {
			
			NodePtr duploper = s->duplicate();
			qep::Select * d = duploper->cast<qep::Select>();
			
			if ( s->refmap.isSubsetOf( lhs->relrefs ) && d->refmap.substitute( lhsKeys, rhsKeys ) ) {
				return lhs->pushdown( ctx, operation, this->operands[0], result )
					&& rhs->pushdown( ctx, duploper, this->operands[1], result );
			}
			
			if ( s->refmap.isSubsetOf( rhs->relrefs ) && d->refmap.substitute( rhsKeys, lhsKeys ) ) {
				return lhs->pushdown( ctx, duploper, this->operands[0], result )
					&& rhs->pushdown( ctx, operation, this->operands[1], result );
			}
		}
	}
	
	if ( joinType != RIGHT && joinType != FULL ) {
		if ( s->refmap.isSubsetOf( lhs->relrefs ) )
			return lhs->pushdown( ctx, operation, this->operands[0], result );
	}
	
	if ( joinType != LEFT && joinType != FULL ) {
		if ( s->refmap.isSubsetOf( rhs->relrefs ) )
			return rhs->pushdown( ctx, operation, this->operands[1], result );
	}
	
	if ( this->joinType == INNER && !this->explicitJoin && s->equijoinCondition() ) {
		this->pushedFilters.push_back( operation );
		result.push_back( operation );
		return true;
	}
	
	return false;
}

void Join::setJoinMethod( char side, const std::string& method )
{
	if ( method != "bind" )
		throw err::Error( err::Error::SEMANTIC, "unsupported join method", method );
	joinMethod = side + method;
}

void Join::processJoinMethod( IContext& ctx, int tblpos )
{
	unsigned boundOperand;
	
	if ( ctx.hasExtrefs( tblpos ) )
		return;
	
	if ( !this->explicitJoin )
		return;
	
	if ( this->joinMethod == "lbind" ) {
		boundOperand = 0;
		this->outerOperand = 1;
		
		if ( this->joinType != INNER && this->joinType != RIGHT )
			return;
		
	} else if ( this->joinMethod == "rbind" ) {
		boundOperand = 1;
		this->outerOperand = 0;
		
		if ( this->joinType != INNER && this->joinType != LEFT )
			return;
		
	} else
		return;
	
	Operator * bound = this->operands[boundOperand]->cast<qep::Operator>();
	Operator * outer = this->operands[this->outerOperand]->cast<qep::Operator>();
	
	NodeList boundKeys;
	NodeList outerKeys;
	
	expr::Function * f = this->condition->cast<expr::Function>();
	if ( !f || !f->equijoinCondition( bound->relrefs, outer->relrefs, boundKeys, outerKeys ) )
		return;
	
	this->p_ctx = &ctx;
	
	
	// create placeholders for the new intermediate named tables
	this->outerName = ctx.createSubPlan( NodePtr(), -1, false, false );
	unsigned outertblpos;
	ctx.findTable( outertblpos, outerName );
	ctx.addReference( tblpos, outertblpos, IContext::refAsTable, true );
	
	std::string outerNameDistinct = ctx.createOuterSubPlan( this->operands[boundOperand] );
	
	
	{ // build the bind join condition and push it down into the bound side
		qep::Select * s = new qep::Select( NodePtr() );
		this->bindJoinFilter = NodePtr( s );
		
		expr::Function * filter = new expr::Function( "IN" );
		for ( unsigned i = 0 ; i < boundKeys.size() ; ++i )
			filter->operands.push_back( NodePtr( new expr::AttributeRef( *boundKeys[i]->cast<expr::AttributeRef>() ) ) );
		filter->operands.push_back( NodePtr( new expr::Function(outerNameDistinct) ) );
		s->filter = NodePtr( filter );
		
		expr::Expression::Context exprctx( ctx, s->refmap, bound->relrefs, tblpos );
		filter->analyze( exprctx, s->filter );
		
		s->relrefs = bound->relrefs;
		s->bindJoinOuterTable = outerNameDistinct ;
		s->bindJoinOuterKeys = outerKeys;
	}
}

void Join::applyBindJoin( RefMap refmap )
{
	qep::Call* outerCall = 0;
	
	{ // process the outer side
		Operator* outer = operands[outerOperand]->cast<Operator>();
		RefMap outerRefMap = refmap.filter( outer->relrefs );
		
		// insert two PROJECTs below the outer operand and continue applyRefMap recursion
		qep::Project* p_sub = new qep::Project( operands[outerOperand] );
		qep::Project* p_top = new qep::Project( NodePtr( p_sub ) );
		operands[outerOperand].reset( p_top );
		
		p_sub->relrefs = p_top->relrefs = outerRefMap.extractRelrefs();
		outerRefMap.project( p_top->columns, outerOperand );
		outerRefMap.project( p_sub->columns, -1 );
		
		outer->applyRefMap( outerRefMap, p_sub->operands[0], -1 );
		p_sub->mergeWithOperand();
		
		RefMap paramRefMap;
		p_sub->treeRefMap( paramRefMap );
		
		// cut the subplan between the two new PROJECTs and place it under outerName
		p_ctx->replaceSubPlan( this->outerName, p_top->operands[0] );
		
		outerCall = new qep::Call;
		outerCall->subName = this->outerName;
		p_top->operands[0].reset( outerCall );
		
		p_ctx->propagateParams( paramRefMap, this->outerName, p_top->operands[0] );
	}
	
	{ // create a distinct PROJECT on the join keys over outerName and place it under bindJoinOuterTable
		qep::Select* bindJoinFilter = this->bindJoinFilter->cast<qep::Select>();
		
		qep::Call* c = new qep::Call;
		c->subName = this->outerName;
		qep::Project* p = new qep::Project( NodePtr( c ) );
		NodePtr root( p );
		
		RefMap paramRefMap;
		for ( unsigned i = 0 ; i < outerCall->params.size() ; ++i ) {
			qep::Call::Param& param_sub = outerCall->params[i];
			qep::Call::Param  param_top = { param_sub.name, param_sub.value->cast<expr::Expression>()->duplicate( paramRefMap ) };
			c->params.push_back( param_top );
		}
		
		for ( unsigned i = 0 ; i < bindJoinFilter->bindJoinOuterKeys.size() ; ++i ) {
			expr::AttributeRef* a = bindJoinFilter->bindJoinOuterKeys[i]->cast<expr::AttributeRef>();
			expr::AttributeRef* a_new = new expr::AttributeRef( *a );
			a_new->operandIndex = -1;
			p->columns.push_back( NodePtr( a_new ) );
		}
		p->distinct = true;
		p->relrefs.push_back( this->outerName );
		
		p_ctx->replaceSubPlan( bindJoinFilter->bindJoinOuterTable, root );
		
		if ( paramRefMap.parameterized() ) {
			expr::Function * in = bindJoinFilter->filter->cast<expr::Function>();
			expr::Function * callf = in->operands.back()->cast<expr::Function>();
			
			p_ctx->propagateParams( paramRefMap, bindJoinFilter->bindJoinOuterTable, callf->call );
			
			// copy the call arguments to the corresponding expr::Function node (callf)
			qep::Call * callc = callf->call->cast<qep::Call>();
			for ( unsigned i = 0 ; i < callc->params.size() ; ++i )
				callf->operands.push_back( callc->params[i].value );
			
			bindJoinFilter->hasParameters = true;
		}
		
		unsigned boundOperand = 1 - outerOperand;
		Operator* bound = operands[boundOperand]->cast<Operator>();
		RefMap boundRefMap = refmap.filter( bound->relrefs );
		
		NodeList dummyList;
		bound->pushdown( *p_ctx, this->bindJoinFilter, this->operands[boundOperand], dummyList );
		
		bound->applyRefMap( boundRefMap, operands[boundOperand], boundOperand );
	}
	
	this->bindJoinFilter.reset();
}

bool Join::shallApplyBindJoin()
{
	return (bool) this->bindJoinFilter;
}

json::Object Union::to_json() const
{
	return Operator::to_json()->add("distinct", distinct ? "true" : "false" );
}

bool Union::pushdown( IContext& ctx, NodePtr operation, NodePtr& holder, NodeList& result )
{
	qep::Select * s = operation->cast<qep::Select>();
	if ( !s )
		return false;
	
	RefMap rm;
	NodePtr duploper = s->duplicate();
	
	qep::Operator * lhs = this->operands[0]->cast<qep::Operator>();
	qep::Operator * rhs = this->operands[1]->cast<qep::Operator>();
	
	return lhs->pushdown( ctx, operation, this->operands[0], result )
		&& rhs->pushdown( ctx, duploper, this->operands[1], result );
}

json::Object Create::to_json() const
{
	return Operator::to_json()
		->add("sub", name)
		->addIf( datastore.length(), "datastore", datastore )
		->addIf( signature.size(), "signature", params_to_json(signature) )
		->addIf( params.size(), "params", params_to_json(params) )
		->addIf( references.size(), "references", json::ArrayV(references)->slim() )
		->addIf( joinedon.size(), "joinedon", json::ArrayV(joinedon)->slim() );
}

json::Object Drop::to_json() const
{
	return Operator::to_json()->add("sub", name);
}

json::Object Call::to_json() const
{
	json::Object a = json::Array();
	for ( unsigned i = 0 ; i < params.size() ; ++i ) {
		json::Object c = json::JSON()
			->add( "name", params[i].name )
			->add( "value", params[i].value->to_json() );
		a->add( c );
	}
	return Operator::to_json()
		->add( "sub", subName )
		->addIf( params.size(), "params", a );
}

bool Call::pushdown( IContext& ctx, NodePtr operation, NodePtr& holder, NodeList& result )
{
	NodePtr thisNode = holder;
	bool r = Operator::pushdown( ctx, operation, holder, result );
	if ( r && !ctx.disablePushdown() ) {
		ctx.pushdown( operation, this->subName, thisNode );
	}
	return r;
}

NodePtr Call::duplicate( RefMap& refmap ) const
{
	Call * c = new Call( *this );
	NodePtr node( c );
	
	for ( unsigned i = 0 ; i < c->params.size() ; ++i ) {
		expr::Expression * e = c->params[i].value->cast<expr::Expression>();
		c->params[i].value = e->duplicate( refmap );
	}
	return node;
}

json::Object Python::to_json() const
{
	return Operator::to_json()
		->add( "code", code )
		->addIf( params.size(), "params", params_to_json(params) )
		->add( "columns", names_to_json(signature)->slim() )
		->add( "signature", types_to_json(signature)->slim() )
		->addIf( references.size(), "references", json::ArrayV(references)->slim() );
}

json::Object Native::to_json() const
{
	return Operator::to_json()
		->add( "datastore", datastore )
		->add( "code", code )
		->addIf( params.size(), "params", params_to_json(params) )
		->add( "columns", names_to_json(signature)->slim() )
		->add( "signature", types_to_json(signature)->slim() )
		->addIf( references.size(), "references", json::ArrayV(references)->slim() );
}

json::Object Transform::to_json() const
{
	return json::JSON()
		->add( "op", operTypeNames[operType] )
		->add( "plan", operands[0]->to_json() )
		->add( "datastore", datastore )
		->addIf( params.size(), "params", params_to_json(params) )
		->add( "signature", types_to_json(signature)->slim() )
		->addIf( references.size(), "references", json::ArrayV(references)->slim() );
}

json::Object Nested::to_json() const
{
	return Operator::to_json()
		->add( "alias", alias );
}

void Nested::applyCatalog( IContext& ctx, int tblposParent )
{
	if ( ctx.hasExtrefs(tblposParent) ) {
		if ( operands[0]->nodeType == NODE_STMT )
			operands[0]->cast<stmt::Statement>()->analyze( ctx, tblposParent );
		
		// workaround to easily discard the initial idea of mixing local and external references
		this->extref = true;
		return;
	}
	
	if ( this->name != "" ) // catalog is already applied
		return;
	
	this->name = ctx.createSubPlan( operands[0], tblposParent, true, true );
	
	if ( operands[0]->parameterized() )
		this->hasParameters = true;
	
	unsigned tblposNew;
	if ( ctx.findTable( tblposNew, this->name ) ) {
		if ( !ctx.addAlias( this->alias, tblposNew ) )
			throw err::Error( err::Error::SEMANTIC, "relation specified more than once", this->alias );

		relrefs.push_back( this->alias );
	} else { // should never happen
		throw err::Error( err::Error::SEMANTIC, "table does not exist", this->name );
	}
}

void Nested::applyRefMap( RefMap refmap, NodePtr& holder, int operandIndex )
{
	if ( operands[0]->nodeType == NODE_STMT )
		operands[0] = operands[0]->cast<stmt::Statement>()->build();
	
	if ( this->extref )
		return;
	
	NodeList columns;
	refmap.project( columns, operandIndex, true );
	
	qep::Project * o = operands[0]->cast<qep::Project>();
	if ( o ) {
		NodeList finalColumns;
		for ( unsigned i = 0 ; i < columns.size() ; ++i ) {
			expr::AttributeRef * a = columns[i]->cast<expr::AttributeRef>();
			finalColumns.push_back( o->columns[a->columnIndex] );
		}
		o->columns = finalColumns;
		o->colNames.clear();
		holder = operands[0];
	} else {
		qep::Project * p = new qep::Project( operands[0] );
		p->columns = columns;
		holder.reset( p );
	}
}

bool Nested::pushdown( IContext& ctx, NodePtr operation, NodePtr& holder, NodeList& result )
{
	bool r = Operator::pushdown( ctx, operation, holder, result );
	if ( r ) {
		ctx.addPushdownCandidate( operation, this->name, NodePtr() );
	}
	return r;
}

json::Object TableRef::to_json() const
{
	return Operator::to_json()
		->add( "name", name )
		->addIf( alias.length(), "alias", alias )
		->addIf( args.size(), "params", json::ArrayO(args) );
}

void TableRef::applyCatalog( IContext& ctx, int tblpos )
{
	for ( unsigned i = 0 ; i < this->args.size() ; ++i ) {
		expr::Expression::Context exprctx( ctx, this->refmap, this->relrefs, tblpos );
		expr::Expression* e = args[i]->cast<expr::Expression>();
		e->analyze( exprctx, args[i] );
		if ( !ctx.hasExtrefs(tblpos) && !e->invariant )
			throw err::Error( err::Error::SEMANTIC, "table arguments must be invariant", e->to_sql() );
		
		if ( e->hasParameters )
			this->hasParameters = true;
	}
	
	if ( ctx.hasExtrefs(tblpos) ) {
		// workaround to easily discard the initial idea of mixing local and external references
		this->extref = true;
		return;
	}
	
	unsigned calltblpos;
	this->call = checkForCall( this->name, ctx, this->args, calltblpos );
	if ( this->call ) {
		if ( this->alias == "" )
			this->alias = this->name;
		
		if ( !ctx.addAlias( this->alias, calltblpos ) )
			throw err::Error( err::Error::SEMANTIC, "relation specified more than once", this->alias );
		
		ctx.addReference( tblpos, calltblpos, IContext::refAsTable, true );
		relrefs.push_back( this->alias );
	} else {
		if ( !ctx.hasExtrefs(tblpos) )
			throw err::Error( err::Error::SEMANTIC, "table does not exist", this->name );
		else
			this->extref = true;
	}
}

void TableRef::applyRefMap( RefMap refmap, NodePtr& holder, int operandIndex )
{
	if ( !this->extref ) {
		qep::Project* p = new qep::Project( this->call );
		p->relrefs = this->relrefs;
		refmap.project( p->columns, operandIndex, true );
		holder.reset( p );
	}
}

bool TableRef::pushdown( IContext& ctx, NodePtr operation, NodePtr& holder, NodeList& result )
{
	bool r = Operator::pushdown( ctx, operation, holder, result );
	if ( r && !ctx.disablePushdown() && !this->extref ) {
		qep::Select * s = operation->cast<qep::Select>();
		if ( s && s->bindJoinOuterTable != "" )
			ctx.pushdown( operation, this->name, this->call );
		else
			ctx.addPushdownCandidate( operation, this->name, this->call );
	}
	return r;
}

void ActionRef::applyCatalog( IContext& ctx, int tblpos )
{
	for ( unsigned i = 0 ; i < this->args.size() ; ++i ) {
		expr::Expression::Context exprctx( ctx, this->refmap, this->relrefs, tblpos );
		expr::Expression* e = args[i]->cast<expr::Expression>();
		e->analyze( exprctx, args[i] );
		if ( !e->invariant )
			throw err::Error( err::Error::SEMANTIC, "action arguments must be invariant", e->to_sql() );
	}
	
	unsigned calltblpos;
	this->call = checkForCall( this->name, ctx, this->args, calltblpos );
	if ( this->call ) {
		ctx.addReference( tblpos, calltblpos, IContext::refAsAction, true );
	} else {
		throw err::Error( err::Error::SEMANTIC, "action does not exist", this->name );
	}
}

void ActionRef::applyRefMap( RefMap refmap, NodePtr& holder, int operandIndex )
{
	holder = this->call;
}

NodePtr checkForCall( const std::string tblname, IContext& ctx, const NodeList& args, unsigned& calltblpos )
{
	if ( ctx.findTable( calltblpos, tblname ) ) {
		
		std::string diffParamCount;
		if ( args.size() > ctx.getParamCount(calltblpos) )
			diffParamCount = "many";
		else if ( args.size() < ctx.getParamCount(calltblpos) )
			diffParamCount = "few";
		
		if ( diffParamCount != "" )
			throw err::Error( err::Error::SEMANTIC, "too " + diffParamCount + " parameters passed", tblname );
		
		qep::Call* c = new qep::Call;
		NodePtr node( c );
		c->subName = tblname;
		
		for ( unsigned i = 0 ; i < args.size() ; ++i ) {
			ParamDef param;
			if ( !ctx.findParam( param, calltblpos, i ) )
				throw err::Error( err::Error::SEMANTIC, "error passing argument " + to_string(i), tblname );
			
			expr::Expression * e = args[i]->cast<expr::Expression>();
			
			// infer the datatype of unknown parameters, e.g. top-level parameters like $1
			if ( e->exprType == expr::Expression::PARAM && e->datatype == TYPE_UNKNOWN && param.datatype != TYPE_UNKNOWN )
					e->datatype = param.datatype;
			
			if ( !is_convertible( e->datatype, param.datatype ) )
				throw err::Error( err::Error::SEMANTIC, "cannot convert parameter value to " + type_to_string(param.datatype) + " to match the signature", tblname + ".$" + param.name );
			
			Call::Param p = { param.name, e->duplicate( c->refmap ) };
			c->params.push_back( p );
		}
		
		return node;
	}
	return NodePtr();
}

} // namespace qep

} // namespace mdbql
