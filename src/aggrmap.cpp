
/*=============================================================================
  Copyright (c) 2016, INRIA, France

  Distributed under the MIT License (See accompanying file LICENSE).
  
  The research leading to this code has been partially funded by the 
  European Commission under FP7 programme project #611068.
=============================================================================*/

#include "expression.hpp"
#include "execplan.hpp"
#include "error.hpp"
#include "aggrmap.hpp"

namespace mdbql {

static const std::string exprPrefix = "expr";
static const std::string aggrPrefix = "aggr";

static void findAndReplaceExpression( NodePtr& searchWhat, const NodeList& searchWhere, bool extref )
{
	expr::Expression * e = searchWhat->cast<expr::Expression>();
	for ( unsigned i = 0 ; i < searchWhere.size() ; ++i ) {
		if ( e->equals( searchWhere[i] ) ) {
			expr::AttributeRef * attref = new expr::AttributeRef;
			attref->datatype = e->datatype;
			if ( extref )
				attref->colref.push_back( searchWhere[i]->cast<expr::Expression>()->alias );
			else
				attref->columnIndex = i;
			searchWhat.reset( attref );
			return;
		}
	}
	
	if ( e->exprType == expr::Expression::ATTRIBUTE_REF )
		throw err::Error( err::Error::SEMANTIC, "column must appear in the GROUP BY clause or be used in an aggregate function", e->to_sql() );
	
	if ( e->exprType == expr::Expression::FUNCTION ) {
		expr::Function * f = e->cast<expr::Function>();
		for ( unsigned i = 0 ; i < f->operands.size() ; ++i )
			findAndReplaceExpression( f->operands[i], searchWhere, extref );
	}
}

void AggrMap::addAggregate( NodePtr& holder )
{
	expr::Expression * e = holder->cast<expr::Expression>();
	for ( unsigned i = 0 ; i < this->aggregates.size() ; ++i ) {
		if ( e->equals( this->aggregates[i][0].holder ) ) {
			this->aggregates[i].push_back( Holder(holder) );
			return;
		}
	}
	
	HolderList newlist;
	newlist.push_back( Holder(holder) );
	this->aggregates.push_back( newlist );
}

void AggrMap::addExpression( NodePtr& holder )
{
	this->expressions.push_back( Holder(holder) );
}

bool AggrMap::hasAggregates() const
{
	return this->aggregates.size() > 0;
}

void AggrMap::validate( bool extref )
{
	qep::Aggregate * oper = aggrOperation->cast<qep::Aggregate>();
	
	if ( extref ) {
		for ( unsigned i = 0 ; i < oper->groupby.size() ; ++i )
			oper->groupby[i]->cast<expr::Expression>()->alias = exprPrefix + to_string(i+1);
	}
	
	for ( unsigned i = 0 ; i < this->expressions.size() ; ++i ) {
		findAndReplaceExpression( this->expressions[i].holder, oper->groupby, extref );
	}
	
	unsigned offset = oper->groupby.size();
	
	for ( unsigned i = 0 ; i < this->aggregates.size() ; ++i ) {
		oper->aggregates.push_back( this->aggregates[i][0].holder );
		expr::Expression * e = oper->aggregates[i]->cast<expr::Expression>();
		
		if ( extref )
			e->alias = aggrPrefix + to_string(i+1);
		
		for ( unsigned j = 0 ; j < this->aggregates[i].size() ; ++j ) {
			expr::AttributeRef * attref = new expr::AttributeRef;
			attref->datatype = e->datatype;
			if ( extref )
				attref->colref.push_back( aggrPrefix + to_string(i+1) );
			else
				attref->columnIndex = offset + i;
			this->aggregates[i][j].holder.reset( attref );
		}
	}
}

}  // namespace mdbql
