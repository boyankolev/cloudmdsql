
/*=============================================================================
  Copyright (c) 2016, INRIA, France

  Distributed under the MIT License (See accompanying file LICENSE).
  
  The research leading to this code has been partially funded by the 
  European Commission under FP7 programme project #611068.
=============================================================================*/

#include "types.hpp"
#include "expression.hpp"
#include "error.hpp"
#include <map>
#include <functional>

namespace mdbql {

// maps a pair of datatypes to their dominating type, if a conversion is possible, or to TYPE_MAX otherwise

class TypesMap : public std::vector< std::vector< DataType > >
{
public:
	TypesMap()
	{
		std::vector< DataType > v;
		
		for ( unsigned i = 0 ; i < TYPE_MAX ; ++i )
			v.push_back( TYPE_MAX );
		
		for ( unsigned i = 0 ; i < TYPE_MAX ; ++i )
			this->push_back( v );
	}
	
	TypesMap& add( DataType from_type, DataType to_type, DataType result_type )
	{
		(*this)[from_type][to_type] = result_type;
		return *this;
	}
};

static const TypesMap typesMap = TypesMap()
	.add(TYPE_INT, TYPE_LONG, TYPE_LONG)
	.add(TYPE_INT, TYPE_FLOAT, TYPE_FLOAT)
	.add(TYPE_INT, TYPE_DOUBLE, TYPE_DOUBLE)
	.add(TYPE_LONG, TYPE_INT, TYPE_LONG)
	.add(TYPE_LONG, TYPE_FLOAT, TYPE_FLOAT)
	.add(TYPE_LONG, TYPE_DOUBLE, TYPE_DOUBLE)
	.add(TYPE_FLOAT, TYPE_INT, TYPE_FLOAT)
	.add(TYPE_FLOAT, TYPE_LONG, TYPE_FLOAT)
	.add(TYPE_FLOAT, TYPE_DOUBLE, TYPE_DOUBLE)
	.add(TYPE_DOUBLE, TYPE_INT, TYPE_DOUBLE)
	.add(TYPE_DOUBLE, TYPE_LONG, TYPE_DOUBLE)
	.add(TYPE_DOUBLE, TYPE_FLOAT, TYPE_DOUBLE)
	.add(TYPE_STRING, TYPE_INT, TYPE_INT)
	.add(TYPE_STRING, TYPE_LONG, TYPE_LONG)
	.add(TYPE_STRING, TYPE_FLOAT, TYPE_FLOAT)
	.add(TYPE_STRING, TYPE_DATE, TYPE_DATE)
	.add(TYPE_STRING, TYPE_TIME, TYPE_TIME)
	.add(TYPE_DATE, TYPE_STRING, TYPE_DATE)
	.add(TYPE_DATE, TYPE_TIME, TYPE_TIME)
	.add(TYPE_TIME, TYPE_STRING, TYPE_TIME)
	.add(TYPE_TIME, TYPE_DATE, TYPE_TIME)
;

bool is_convertible( DataType from_type, DataType to_type )
{
	if ( from_type == TYPE_UNKNOWN )
		return true;
	if ( from_type == to_type )
		return true;
	return typesMap[from_type][to_type] != TYPE_MAX;
}

static bool is_comparable( DataType lhs_type, DataType rhs_type )
{
	return is_convertible(lhs_type, rhs_type) || is_convertible(rhs_type, lhs_type);
}

DataType get_result_type( DataType lhs_type, DataType rhs_type )
{
	if ( lhs_type == rhs_type )
		return lhs_type;
	if ( lhs_type == TYPE_UNKNOWN )
		return rhs_type;
	if ( rhs_type == TYPE_UNKNOWN )
		return lhs_type;
	if ( typesMap[lhs_type][rhs_type] != TYPE_MAX )
		return typesMap[lhs_type][rhs_type];
	return typesMap[rhs_type][lhs_type];
}

static bool is_numeric( DataType dt )
{
	return dt == TYPE_INT || dt == TYPE_LONG || dt == TYPE_FLOAT || dt == TYPE_DOUBLE || dt == TYPE_UNKNOWN;
}

static bool is_numeric_compatible( DataType dt )
{
	return is_convertible( dt, TYPE_INT )
		|| is_convertible( dt, TYPE_LONG )
		|| is_convertible( dt, TYPE_FLOAT )
		|| is_convertible( dt, TYPE_DOUBLE )
	;
}


typedef std::function<DataType (expr::Function&)> FunctionValidator;

struct FInfo
{
	FInfo() {}
	
	FInfo( const std::string& name, bool isAggregate, const FunctionValidator& validator )
		: name(name), isAggregate(isAggregate), validate(validator)
	{}
	
	std::string name;
	bool isAggregate;
	FunctionValidator validate;
};

class FunctionInfo : public std::map< std::string, FInfo >
{
public:
	FunctionInfo& operator<<( const FInfo& funcInfo ) {
		(*this)[funcInfo.name] = funcInfo;
		return *this;
	}
};

static void inferParamType( expr::Expression& thisExpr, DataType thatType )
{ // to infer the datatype of unknown parameters, e.g. top-level parameters like $1
	if ( thisExpr.exprType == expr::Expression::PARAM && thisExpr.datatype == TYPE_UNKNOWN && thatType != TYPE_UNKNOWN )
		thisExpr.datatype = thatType;
}

static void inferParamType( expr::Expression& thisExpr, expr::Expression& thatExpr )
{
	inferParamType( thisExpr, thatExpr.datatype );
	inferParamType( thatExpr, thisExpr.datatype );
}

static DataType validateArithmetic( expr::Function& f )
{
	expr::Expression * lhs = f.operands[0]->cast<expr::Expression>();
	expr::Expression * rhs = f.operands[1]->cast<expr::Expression>();
	
	inferParamType( *lhs, *rhs );
	
	DataType resultType = get_result_type(lhs->datatype, rhs->datatype);
	if ( !is_numeric(resultType) )
		throw err::Error( err::Error::SEMANTIC, "operands of an arithmetic operation must be convertible to numeric types", f.to_sql() );
	
	return resultType;
}

static DataType validateMinus( expr::Function& f )
{
	if ( f.operands.size() > 1 )
		return validateArithmetic( f );
	
	expr::Expression * operand = f.operands[0]->cast<expr::Expression>();
	
	if ( !is_numeric(operand->datatype) )
		throw err::Error( err::Error::SEMANTIC, "operand of - must be numeric", f.to_sql() );
	
	return operand->datatype;
}

static DataType validateStringBinary( DataType resultType, expr::Function& f )
{
	expr::Expression * lhs = f.operands[0]->cast<expr::Expression>();
	expr::Expression * rhs = f.operands[1]->cast<expr::Expression>();
	
	inferParamType( *lhs, TYPE_STRING );
	inferParamType( *rhs, TYPE_STRING );
	
	if ( !is_convertible(lhs->datatype, TYPE_STRING) || !is_convertible(rhs->datatype, TYPE_STRING) )
		throw err::Error( err::Error::SEMANTIC, "operands must be convertible to string", f.to_sql() );
	
	return resultType;
}

static DataType validateComparison( expr::Function& f )
{
	expr::Expression * operand = f.operands[0]->cast<expr::Expression>();
	
	for ( unsigned i = 1 ; i < f.operands.size() ; ++i ) {
		expr::Expression * value = f.operands[i]->cast<expr::Expression>();
		
		inferParamType( *operand, *value );
		
		if ( !is_comparable(operand->datatype, value->datatype) )
			throw err::Error( err::Error::SEMANTIC, "operands of a comparison must be compatible", f.to_sql() );
	}
	
	return TYPE_BOOL;
}

static DataType validateIn( expr::Function& f )
{
	if ( f.operands.size() == 2 ) {
		
		expr::Function * rhs = f.operands[1]->cast<expr::Function>();
		if ( rhs && rhs->call ) {
			
			expr::Function * lhs = f.operands[0]->cast<expr::Function>();
			if ( lhs && lhs->function == "#ARRAY" ) {
				
				if ( lhs->signature.size() > rhs->signature.size() )
					throw err::Error( err::Error::SEMANTIC, "left operand of IN operator has too many elements", f.to_sql() );
				
				for ( unsigned i = 0 ; i < lhs->signature.size() ; ++i )
					if ( !is_comparable(lhs->signature[i], rhs->signature[i]) )
						throw err::Error( err::Error::SEMANTIC, "operands of a comparison must be compatible", f.to_sql() );
				
				return TYPE_BOOL;
			}
		}
	}
	
	return validateComparison( f );
}

static DataType validateLogical( expr::Function& f )
{
	for ( unsigned i = 0 ; i < f.operands.size() ; ++i ) {
		expr::Expression * operand = f.operands[i]->cast<expr::Expression>();
		
		inferParamType( *operand, TYPE_BOOL );
	
		if ( !is_convertible(operand->datatype, TYPE_BOOL) )
			throw err::Error( err::Error::SEMANTIC, "operands of a logical operation must be convertible to boolean", f.to_sql() );
	}
	
	return TYPE_BOOL;
}

static DataType validateCaseValue( DataType currentType, expr::Expression * value )
{
	DataType resultType = get_result_type( currentType, value->datatype );
	if ( resultType == TYPE_MAX )
		throw err::Error( err::Error::SEMANTIC, "cannot convert expression to " + type_to_string(currentType), value->to_sql() );
	return resultType;
}

static DataType validateCase( expr::Function& f )
{
	DataType resultType = TYPE_UNKNOWN;
	
	expr::Expression * operand = f.operands[0]->cast<expr::Expression>();
	
	unsigned i = 1;
	for ( ; i < f.operands.size()-1 ; i += 2 ) {
		
		expr::Expression * condition = f.operands[i]->cast<expr::Expression>();
		
		inferParamType( *operand, *condition );
		
		if ( !is_comparable( operand->datatype, condition->datatype ) ) {
			if ( operand->exprType == expr::Expression::CONST && operand->datatype == TYPE_BOOL && operand->cast<expr::Const>()->value == "true" )
				throw err::Error( err::Error::SEMANTIC, "condition must be convertible to boolean", condition->to_sql() );
			else
				throw err::Error( err::Error::SEMANTIC, "operands of a comparison must be compatible", f.to_sql() );
		}
		
		resultType = validateCaseValue( resultType, f.operands[i+1]->cast<expr::Expression>() );
	}
	if ( i == f.operands.size() - 1 )
		resultType = validateCaseValue( resultType, f.operands[i]->cast<expr::Expression>() );
	
	return resultType;
}

static DataType validateArray( expr::Function& f )
{
	for ( unsigned i = 0 ; i < f.operands.size() ; ++i ) {
		expr::Expression * e = f.operands[i]->cast<expr::Expression>();
		f.signature.push_back( e->datatype );
	}
	
	return TYPE_ARRAY;
}

static DataType validateAtArray( expr::Function& f )
{
	expr::Expression * array = f.operands[0]->cast<expr::Expression>();
	expr::Const * indexConst = f.operands[1]->cast<expr::Const>();
	
	if ( !array || array->datatype == TYPE_UNKNOWN || !indexConst || indexConst->datatype != TYPE_INT )
		return TYPE_UNKNOWN;
	
	if ( array->signature.size() == 0 ) {
		if ( array->datatype != TYPE_ARRAY )
			throw err::Error( err::Error::SEMANTIC, "cannot get element of non-array type " + type_to_string(array->datatype), f.to_sql() );
		return TYPE_UNKNOWN;
	}
	
	unsigned index = atoi(indexConst->value.c_str());
	
	if ( array->signature.size() <= index )
		throw err::Error( err::Error::SEMANTIC, "array index out of range ", f.to_sql() );
	
	return array->signature[index];
}

static DataType validateAtDictionary( expr::Function& f )
{
	expr::Expression * dictionary = f.operands[0]->cast<expr::Expression>();
	
	if ( dictionary->datatype != TYPE_DICT && dictionary->datatype != TYPE_UNKNOWN )
		throw err::Error( err::Error::SEMANTIC, "cannot get element of non-dictionary type " + type_to_string(dictionary->datatype), f.to_sql() );
	
	return TYPE_UNKNOWN;
}

static DataType validateSum( expr::Function& f )
{
	expr::Expression * operand = f.operands[0]->cast<expr::Expression>();
	
	if ( !is_numeric(operand->datatype) )
		throw err::Error( err::Error::SEMANTIC, "operand of SUM must be numeric", f.to_sql() );
	
	return operand->datatype;
}

static DataType validateAvg( expr::Function& f )
{
	expr::Expression * operand = f.operands[0]->cast<expr::Expression>();
	
	if ( !is_numeric(operand->datatype) )
		throw err::Error( err::Error::SEMANTIC, "operand of AVG must be numeric", f.to_sql() );
	
	if ( operand->datatype == TYPE_UNKNOWN || operand->datatype == TYPE_DOUBLE )
		return operand->datatype;
	
	return TYPE_FLOAT;
}

static DataType validateExtreme( expr::Function& f )
{
	return f.operands[0]->cast<expr::Expression>()->datatype;
}

static DataType validateCast( expr::Function& f )
{
	return f.datatype;
}

static FunctionInfo functions = FunctionInfo()
	<< FInfo( "+", false, validateArithmetic )
	<< FInfo( "-", false, validateMinus )
	<< FInfo( "*", false, validateArithmetic )
	<< FInfo( "/", false, validateArithmetic )
	<< FInfo( "||", false, [](expr::Function& f) { return validateStringBinary(TYPE_STRING, f);} )
	<< FInfo( "=", false, validateComparison )
	<< FInfo( "<>", false, validateComparison )
	<< FInfo( "<", false, validateComparison )
	<< FInfo( "<=", false, validateComparison )
	<< FInfo( ">", false, validateComparison )
	<< FInfo( ">=", false, validateComparison )
	<< FInfo( "NOT", false, validateLogical )
	<< FInfo( "AND", false, validateLogical )
	<< FInfo( "OR", false, validateLogical )
	<< FInfo( "XOR", false, validateLogical )
	<< FInfo( "IS NULL", false, [](expr::Function& dummy) { return TYPE_BOOL;} )
	<< FInfo( "IN", false, validateIn )
	<< FInfo( "BETWEEN", false, validateComparison )
	<< FInfo( "LIKE", false, [](expr::Function& f) { return validateStringBinary(TYPE_BOOL, f);} )
	<< FInfo( "CASE", false, validateCase )
	<< FInfo( "CAST", false, validateCast )
	<< FInfo( "#ARRAY", false, validateArray )
	<< FInfo( "#DICTIONARY", false, [](expr::Function& dummy) { return TYPE_DICT;} )
	<< FInfo( "@ARRAY", false, validateAtArray )
	<< FInfo( "@DICTIONARY", false, validateAtDictionary )
	<< FInfo( "row_number", false, [](expr::Function& dummy) { return TYPE_INT;} )
	<< FInfo( "count", true, [](expr::Function& dummy) { return TYPE_INT;} )
	<< FInfo( "sum", true, validateSum )
	<< FInfo( "avg", true, validateAvg )
	<< FInfo( "min", true, validateExtreme )
	<< FInfo( "max", true, validateExtreme )
;

bool is_aggregate( const std::string& func )
{
	auto it = functions.find( func );
	if ( it == functions.end() )
		return false;
	return it->second.isAggregate;
}

DataType validate_function( NodePtr funcnode )
{
	expr::Function * f = funcnode->cast<expr::Function>();
	
	auto it = functions.find( f->function );
	if ( it == functions.end() )
		return TYPE_UNKNOWN;
	
	return it->second.validate( *f );
}

} // namespace mdbql
