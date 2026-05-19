
/*=============================================================================
  Copyright (c) 2016, INRIA, France

  Distributed under the MIT License (See accompanying file LICENSE).
  
  The research leading to this code has been partially funded by the 
  European Commission under FP7 programme project #611068.
=============================================================================*/

#include "expression.hpp"
#include "statement.hpp"
#include "error.hpp"
#include "utils.hpp"
#include "execplan.hpp"

static const char escapeSymbol = '\\';
static const std::string escapeWhat = "\\\n\r\t\"\'";
static const std::string escapeHow = "\\nrt\"\'";

static std::string escape( const std::string& str )
{
	return mdbql::escape( str, escapeSymbol, escapeWhat, escapeHow );
}

namespace mdbql {

namespace expr {

static void duplicateFuncOperands( expr::Function * f, RefMap& refmap )
{
	for( unsigned i = 0 ; i < f->operands.size() ; ++i ) {
		expr::Expression * e = f->operands[i]->cast<expr::Expression>();
		f->operands[i] = e->duplicate( refmap );
	}
	
	if ( f->call ) {
		qep::Call * c = f->call->cast<qep::Call>();
		f->call = c->duplicate( refmap );
	}
	
}

template <typename T>
static NodePtr duplicateExpr( const T& object )
{
	return NodePtr(new T(object));
}

template <class T, class E = expr::Expression, class C = qep::Call>
static NodePtr duplicateFunc( const T& object, RefMap& refmap )
{
	T * f = new T( object );
	NodePtr node( f );
	
	duplicateFuncOperands( f, refmap );
	
	return node;
}

json::Object Expression::to_json() const
{ // default implementation
    return json::JSON()->add("expr", exprTypeNames[exprType]);
}

void Expression::analyze( Context exprctx, NodePtr& holder )
{ // default implementation
}

bool Expression::equals( NodePtr rhs ) const
{ // default implementation
	return false;
}

bool Expression::substitute( const NodeList& columns, NodePtr& holder, RefMap& refmap, bool extref )
{ // default implementation
	return true;
}

json::Object AttributeRef::to_json() const
{
	if ( columnIndex >= 0 ) {
		json::Object a = json::Array()->slim()
			->add( to_string(columnIndex) )
			->addIf( operandIndex >= 0, to_string(operandIndex) );
		return Expression::to_json()->slim()->add("colref", a);
	}
	
	return Expression::to_json()->slim()->add("colref", json::ArrayV(colref)->slim());
}

std::string AttributeRef::to_sql() const
{
	std::string result;
	for ( int i = this->colref.size() - 1 ; i >= 0 ; --i )
		result += this->colref[i] + ( i > 0 ? "." : "");
	if ( this->order != ORDER_NONE )
		result += this->order == ORDER_DESC ? " DESC" : " ASC";
	return result;
}

void AttributeRef::analyze( Context exprctx, NodePtr& holder )
{
	RefMap r;
	r.initialize( exprctx.stmtctx, exprctx.relrefs, holder, exprctx.stmtctx.hasExtrefs(exprctx.tblpos) );
	exprctx.refmap.merge( r );
	this->invariant = false;
}

bool AttributeRef::equals( NodePtr rhs ) const
{
	AttributeRef* that = rhs->cast<AttributeRef>();
	if (!that) return false;
	return this->colref == that->colref;
}

NodePtr AttributeRef::duplicate( RefMap& refmap ) const
{
	NodePtr a = duplicateExpr( *this );
	refmap.addAttributeRef( a );
	return a;
}

bool AttributeRef::substitute( const NodeList& columns, NodePtr& holder, RefMap& refmap, bool extref )
{
	if ( this->columnIndex >= columns.size() )
		return false;
	
	expr::Expression * e = columns[ this->columnIndex ]->cast<expr::Expression>();
	holder = e->duplicate( refmap );
	return true;
}

json::Object Const::to_json() const
{
	return Expression::to_json()->slim()->add("datatype", type_to_string(datatype))->add("value", value);
}

std::string Const::to_sql() const
{
	switch ( this->datatype ) {
		case TYPE_NULL: return "NULL";
		case TYPE_BOOL: return value;
		case TYPE_INT:
		case TYPE_LONG:
		case TYPE_FLOAT:
		case TYPE_DOUBLE: return to_string(value);
		case TYPE_STRING: return "\'" + ::escape(value) + "\'";
		case TYPE_DATE:
		case TYPE_TIME: return "T\'" + ::escape(value) + "\'";
		case TYPE_BITARR: return "B\'" + ::escape(value) + "\'";
		case TYPE_BINARY: return "H\'" + ::escape(value) + "\'";
	}
	return "<" + value + ">";
}

bool Const::equals( NodePtr rhs ) const
{
	Const* that = rhs->cast<Const>();
	if (!that) return false;
	return this->datatype == that->datatype && this->value == that->value;
}

NodePtr Const::duplicate( RefMap& refmap ) const
{
	return duplicateExpr( *this );
}

json::Object Param::to_json() const
{
	return Expression::to_json()->slim()->add("name", name);
}

std::string Param::to_sql() const
{
	return "$" + name;
}

void Param::analyze( Context exprctx, NodePtr& holder )
{
	this->hasParameters = true;
	
	ParamDef paramDef;
	bool found = false;
	
	if ( this->name[0] >= '0' && this->name[0] <= '9' ) {
		if ( exprctx.tblpos == -1 ) {
			this->datatype = TYPE_UNKNOWN;
			exprctx.refmap.addParam( holder );
			return;
		} else
			found = exprctx.stmtctx.findParam( paramDef, exprctx.tblpos, atoi(this->name.c_str())-1 );
	} else if ( exprctx.tblpos >= 0 )
		found = exprctx.stmtctx.findParam( paramDef, exprctx.tblpos, this->name );
	
	if ( !found )
		throw err::Error( err::Error::SEMANTIC, "parameter does not exist", this->to_sql() );
	
	this->name = paramDef.name;
	this->datatype = paramDef.datatype;
	
	exprctx.refmap.addParam( holder );
}

bool Param::equals( NodePtr rhs ) const
{
	Param* that = rhs->cast<Param>();
	if (!that) return false;
	return this->name == that->name;
}

NodePtr Param::duplicate( RefMap& refmap ) const
{
	NodePtr p = duplicateExpr( *this );
	refmap.addParam( p );
	return p;
}

json::Object Function::to_json() const
{
	if ( this->function == "IN" ) {
		
		expr::Function * f = this->operands.back()->cast<expr::Function>();
		if ( f && f->call ) {
			expr::InSelect inquery;
			for ( unsigned i = 0 ; i < this->operands.size() - 1 ; ++i )
				inquery.operands.push_back( this->operands[i] );
			inquery.subselect = f->call;
			return inquery.to_json();
		}
	}
	
	if ( this->call )
		return json::JSON()->add("expr", "op")
			->add( "value", this->call->to_json() );
	
	return Expression::to_json()
		->add( "function", function )
		->addIf( operands.size(), "operands", json::ArrayO(operands) );
}

std::string Function::to_sql() const
{
	if ( function == "BETWEEN" )
		return operands[0]->to_sql() + " BETWEEN " + operands[1]->to_sql() + " AND " + operands[2]->to_sql();
	
	if ( function.length() && function[0] == '@' )
		return operands[0]->to_sql() + "[" + operands[1]->to_sql() + "]";
	
	std::string operandsStr;
	for ( unsigned i = 0 ; i < operands.size() ; ++i )
		operandsStr += operands[i]->to_sql() + (i < operands.size() - 1 ? ", " : "");
	
	if ( function == "#ARRAY" )
		return "[" + operandsStr + "]";
	
	return function + "(" + operandsStr + ")";
}

static void translateAtColumn( Function * func, IContext& ctx )
{
	Function * scalar = func->operands[0]->cast<Function>();
	if ( !scalar->call )
		throw err::Error( err::Error::SEMANTIC, "scalar function does not exist", scalar->function );
	
	unsigned tblpos;
	ctx.findTable( tblpos, scalar->function );
	
	Const * c = func->operands[1]->cast<Const>();
	IContext::ColDef coldef;
	if ( !ctx.findColumn( coldef, tblpos, c->value ) )
		throw err::Error( err::Error::SEMANTIC, "scalar function column does not exist", scalar->function + "." + c->value );
	
	func->function = "@ARRAY";
	func->operands[1].reset( new Const( (int)coldef.colpos ) );
}

void Function::analyze( Context exprctx, NodePtr& holder )
{
	if ( checkForAggregate( exprctx, holder ) )
		return;
	
	this->hasAggregates = false;
	for ( unsigned i = 0 ; i < operands.size() ; ++i ) {
		
		if ( i == operands.size() - 1 && this->function == "IN" )
			exprctx.IN_target = true;
		
		Expression* e = this->operands[i]->cast<Expression>();
		e->analyze( exprctx, this->operands[i] );
		
		if ( this->invariant && !e->invariant )
			this->invariant = false;
		
		if ( !this->hasParameters && e->hasParameters )
			this->hasParameters = true;
		
		if ( exprctx.allowAggregates ) {
			if ( e->hasAggregates ) {
				if ( !this->hasAggregates ) {
					for ( unsigned j = 0 ; j < i ; ++j )
						exprctx.aggrmap.addExpression( this->operands[j] );
					this->hasAggregates = true;
				}
			} else {
				if ( this->hasAggregates )
					exprctx.aggrmap.addExpression( this->operands[i] );
			}
		}
	}
	
	if ( !checkForCall( exprctx ) ) {
		
		if ( !exprctx.stmtctx.hasExtrefs( exprctx.tblpos ) ) {
			
			if ( this->function == "@COLUMN" )
				translateAtColumn( this, exprctx.stmtctx );
			
			this->datatype = validate_function( holder );
		}
		
		if ( this->function == "IN" && this->operands.size() == 2 ) {
			
			NodePtr rhsNode = this->operands[1];
			expr::Function * rhs = rhsNode->cast<expr::Function>();
			expr::Function * lhs = this->operands[0]->cast<expr::Function>();
			
			if ( lhs && rhs && lhs->function == "#ARRAY" && rhs->call ) {
				NodeList lhsOperands = lhs->operands;
				this->operands = lhsOperands;
				this->operands.push_back( rhsNode );
			}
		}
		
	}
}

bool Function::checkForAggregate( Context exprctx, NodePtr& holder )
{
	if ( !is_aggregate( this->function ) )
		return false;
	
	if ( !exprctx.allowAggregates )
		throw err::Error( err::Error::SEMANTIC, "aggregates not allowed here", this->to_sql() );
	
	if ( operands.size() != 1 )
		throw err::Error( err::Error::SEMANTIC, "invalid number of arguments to aggregate", this->to_sql() );
	
	if ( this->function == "count" ) {
		expr::AttributeRef * a = operands[0]->cast<expr::AttributeRef>();
		if ( a && a->colref.size() == 1 && a->colref[0] == "*" )
			operands.clear();
	}
	
	if ( operands.size() == 1 ) {
		exprctx.allowAggregates = false;
		
		Expression* e = operands[0]->cast<Expression>();
		e->analyze( exprctx, operands[0] );
	}
	
	if ( !exprctx.stmtctx.hasExtrefs( exprctx.tblpos ) )
		this->datatype = validate_function( holder );
	
	this->hasAggregates = true;
	exprctx.aggrmap.addAggregate( holder );
	
	this->invariant = false;
	
	return true;
}

bool Function::checkForCall( Context exprctx )
{
	if ( exprctx.IN_target || !exprctx.stmtctx.hasExtrefs( exprctx.tblpos ) )
	{ // allow named table function references only in CQE side or for "... IN func()" expressions
		unsigned calltblpos;
		this->call = qep::checkForCall( this->function, exprctx.stmtctx, this->operands, calltblpos );
		
		if ( this->call ) {
			if ( !this->invariant && exprctx.stmtctx.hasExtrefs( exprctx.tblpos ) )
				throw err::Error( err::Error::SEMANTIC, "arguments to named table functions must be invariant when invoked from a datastore subquery", this->to_sql() );
			
			exprctx.stmtctx.addReference( exprctx.tblpos, calltblpos, exprctx.IN_target ? IContext::refAsTable : IContext::refAsScalar, true );
			
			if ( exprctx.selectNode )
				exprctx.selectNode->cast<qep::Select>()->references.push_back( this->function );
			
			this->scalar = !exprctx.IN_target;
			
			IContext::ColDef coldef;
			this->datatype = TYPE_UNKNOWN;
			if ( exprctx.stmtctx.findColumn( coldef, calltblpos, 0 ) )
				this->datatype = coldef.datatype;
			
			unsigned numcols = exprctx.stmtctx.getTableSize( calltblpos );
			for ( unsigned i = 0 ; i < numcols ; ++i ) {
				IContext::ColDef coldef;
				if ( exprctx.stmtctx.findColumn( coldef, calltblpos, i ) )
					this->signature.push_back( coldef.datatype );
				else // should never happen
					this->signature.push_back( TYPE_UNKNOWN );
			}
		}
		
		exprctx.IN_target = false;
	}
	
	return (bool)this->call;
}

bool Function::equijoinCondition( const StringList& relrefs1, const StringList& relrefs2, NodeList& attrefs1, NodeList& attrefs2 )
{
	if ( this->function == "=" ) {
		AttributeRef* lhs = this->operands[0]->cast<AttributeRef>();
		AttributeRef* rhs = this->operands[1]->cast<AttributeRef>();
		
		if ( !lhs || !rhs || lhs->colref.size() < 2 || rhs->colref.size() < 2 )
			return false;
		
		if ( in_list( lhs->colref[1], relrefs1 ) && in_list( rhs->colref[1], relrefs2 ) ) {
			attrefs1.push_back( this->operands[0] );
			attrefs2.push_back( this->operands[1] );
			return true;
		}
		
		if ( in_list( lhs->colref[1], relrefs2 ) && in_list( rhs->colref[1], relrefs1 ) ) {
			attrefs1.push_back( this->operands[1] );
			attrefs2.push_back( this->operands[0] );
			return true;
		}
		
		return false;
	
	} else if ( this->function == "AND" ) {
		for ( unsigned i = 0 ; i < this->operands.size() ; ++i ) {
			Expression* e = this->operands[i]->cast<Expression>();
			
			if ( e->equals( NodePtr( new expr::Const(true) ) ) )
				continue;
			
			Function* f = e->cast<Function>();
			if ( !f || !f->equijoinCondition( relrefs1, relrefs2, attrefs1, attrefs2 ) )
				return false;
		}
		return true;
	
	} else
		return false;
}

bool Function::equals( NodePtr rhs ) const
{
	Function* that = rhs->cast<Function>();
	if (!that) return false;
	
	if ( this->function != that->function || this->operands.size() != that->operands.size() || this->datatype != that->datatype )
		return false;
	
	for ( unsigned i = 0 ; i < this->operands.size() ; ++i ) {
		Expression* e = this->operands[i]->cast<Expression>();
		if ( !e || !e->equals(that->operands[i]) )
			return false;
	}
	return true;
}

NodePtr Function::duplicate( RefMap& refmap ) const
{
	return duplicateFunc( *this, refmap );
}

bool Function::substitute( const NodeList& columns, NodePtr& holder, RefMap& refmap, bool extref )
{
	for ( unsigned i = 0 ; i < this->operands.size() ; ++i ) {
		expr::Expression * e = this->operands[i]->cast<expr::Expression>();
		if ( !e->substitute( columns, this->operands[i], refmap, extref ) )
			return false;
	}
	
	if ( this->call ) {
		if ( extref && (!this->invariant || this->scalar) )
			return false;
		
		qep::Call * c = this->call->cast<qep::Call>();
		for ( unsigned i = 0 ; i < c->params.size() ; ++i ) {
			expr::Expression * e = c->params[i].value->cast<expr::Expression>();
			if ( !e->substitute( columns, c->params[i].value, refmap, extref ) )
				return false;
		}
	}
	
	return true;
}

std::string Operation::to_sql() const
{
	std::string oper = this->function;
	if ( this->operands.size() == 2 )
		return "(" + this->operands[0]->to_sql() + ") " + oper + " (" + this->operands[1]->to_sql() + ")";
	return oper + "(" + this->operands[0]->to_sql() + ")";
}

NodePtr Operation::duplicate( RefMap& refmap ) const
{
	return duplicateFunc( *this, refmap );
}

std::string FuncCase::to_sql() const
{
	std::string expr;
	std::string o = operands[0]->to_sql();
	unsigned i = 1;
	for ( ; i < operands.size() - 1 ; i += 2 )
		expr += " WHEN " + (o == "true" ? "" : (o + " = ")) + operands[i]->to_sql() 
		      + " THEN " + operands[i+1]->to_sql();
	if ( i == operands.size() - 1 )
		expr += " ELSE " + operands[i]->to_sql();
	return "CASE" + expr + " END";
}

NodePtr FuncCase::duplicate( RefMap& refmap ) const
{
	return duplicateFunc( *this, refmap );
}

json::Object FuncCast::to_json() const
{
	return Function::to_json()->add("datatype", type_to_string(datatype));
}

std::string FuncCast::to_sql() const
{
	return "CAST(" + operands[0]->to_sql() + " AS " + type_to_string(datatype) + ")";
}

NodePtr FuncCast::duplicate( RefMap& refmap ) const
{
	return duplicateFunc( *this, refmap );
}

json::Object InValues::to_json() const
{
	return json::JSON()->add("expr", "inlist")
		->add( "operands", json::Array()->add(operands[0]->to_json()) )
		->add( "values", json::ArrayO( NodeList( operands.begin()+1, operands.end() ) ) );
}

std::string InValues::to_sql() const
{
	std::string valuestr;
	for ( unsigned i = 1 ; i < operands.size() ; ++i )
		valuestr += operands[i]->to_sql() + (i < operands.size() - 1 ? ", " : "");
	return operands[0]->to_sql() + " IN (" + valuestr + ")";
}

NodePtr InValues::duplicate( RefMap& refmap ) const
{
	return duplicateFunc( *this, refmap );
}

json::Object InSelect::to_json() const
{
	return json::JSON()->add("expr", "inquery")
		->add( "operands", json::ArrayO(operands) )
		->add( "values", subselect->to_json() );
}

std::string InSelect::to_sql() const
{
	std::string sql_operands = operands[0]->to_sql();
	if ( operands.size() > 1 ) {
		for ( unsigned i = 1 ; i < operands.size() ; ++i )
			sql_operands += ", " + operands[i]->to_sql();
		sql_operands = "(" + sql_operands + ")";
	}
	return sql_operands + " IN (" + subselect->to_sql() + ")";
}

void InSelect::analyze( Context exprctx, NodePtr& holder )
{
	Function::analyze( exprctx, holder );
	subselect = subselect->cast<stmt::Statement>()->analyzeAndBuild( exprctx.stmtctx, exprctx.tblpos );
}

bool InSelect::equals( NodePtr rhs ) const
{ return false; }

NodePtr InSelect::duplicate( RefMap& refmap ) const
{
	return duplicateFunc( *this, refmap );
}

} // namespace expr

} // namespace mdbql
