
/*=============================================================================
  Copyright (c) 2016, INRIA, France

  Distributed under the MIT License (See accompanying file LICENSE).
  
  The research leading to this code has been partially funded by the 
  European Commission under FP7 programme project #611068.
=============================================================================*/

#define TYPE_INT_MAX  2147483647

#include <boost/spirit/include/qi.hpp>
#include <boost/spirit/include/lex_lexertl.hpp>
#include <boost/spirit/include/phoenix_core.hpp>
#include <boost/spirit/include/phoenix_operator.hpp>

#include "mdbql.hpp"
#include "keywords.hpp"
#include "expression.hpp"
#include "statement.hpp"
#include "execplan.hpp"
#include "utils.hpp"
#include "error.hpp"
#include "callback.hpp"

namespace qi = boost::spirit::qi;
namespace lex = boost::spirit::lex;

using qi::_1;
using qi::_2;
using qi::_val;
using boost::fusion::at_c;


static const char escapeSymbol = '\\';
static const std::string escapeWhat = "\\\n\r\t\"\'";
static const std::string escapeHow = "\\nrt\"\'";

static std::string unescape( const std::string& str )
{
	return mdbql::unescape( str, escapeSymbol, escapeWhat, escapeHow );
}

static long long hex2int( const std::string& str )
{
	return strtoll( str.c_str(), NULL, 16 );
}

namespace mdbql {

static DataType string_to_type( const std::string& str )
{
	std::string typestr = str;
	if ( typestr == "object" || typestr == "unknown" )
		return TYPE_UNKNOWN;
	if ( typestr == "bool" || typestr == "boolean" )
		return TYPE_BOOL;
	if ( typestr == "int" || typestr == "integer" )
		return TYPE_INT;
	if ( typestr == "long" )
		return TYPE_LONG;
	if ( typestr == "float" )
		return TYPE_FLOAT;
	if ( typestr == "double" )
		return TYPE_DOUBLE;
	if ( typestr == "string" || typestr == "varchar" )
		return TYPE_STRING;
	if ( typestr == "date" )
		return TYPE_DATE;
	if ( typestr == "timestamp" || typestr == "datetime" )
		return TYPE_TIME;
	if ( typestr == "binary" )
		return TYPE_BINARY;
	if ( typestr == "array" )
		return TYPE_ARRAY;
	if ( typestr == "dictionary" || typestr == "json" )
		return TYPE_DICT;
	throw err::Error( err::Error::SEMANTIC, "unknown data type", typestr );
}

struct process_kw_t {

	template <typename It, typename IdType, typename pass_flag, typename Ctx>
	void operator()( It& f, It& l, pass_flag& pass, IdType& id, Ctx& ctx )
	{
		std::string raw(f, l);
		
		if ( raw.size() >= 2 && raw[0] == '-' && raw[1] == '-' ) {
			while ( l && *l != '\n' )
				++l;
			pass = lex::pass_flags::pass_ignore;
			return;
		}
		
		Keyword kw = findKeyword( raw );
		if ( kw != KW_NONE )
			id = (IdType)( kw );
		else
			ctx.set_value( downcase( raw ) );
	}
} process_identifier, process_op_chars;

struct process_param_t {

	template <typename It, typename IdType, typename pass_flag, typename Ctx>
	void operator()( It& f, It& l, pass_flag& pass, IdType& id, Ctx& ctx )
	{
		ctx.set_value( downcase( std::string(f+1, l) ) );
	}
} process_parameter;

struct process_string_const_t {

	template <typename It, typename IdType, typename pass_flag, typename Ctx>
	void operator()( It& f, It& l, pass_flag& pass, IdType& id, Ctx& ctx )
	{
		std::string raw( f+1, l-1 );
		ctx.set_value( ::unescape( raw ) );
	}
} process_quoted, process_string_const;

struct process_special_const_t {

	template <typename It, typename IdType, typename pass_flag, typename Ctx>
	void operator()( It& f, It& l, pass_flag& pass, IdType& id, Ctx& ctx )
	{
		std::string raw( f+2, l-1 );
		ctx.set_value( raw );
	}
} process_special_const;

struct process_num_const_t {

	template <typename It, typename IdType, typename pass_flag, typename Ctx>
	void operator()( It& f, It& l, pass_flag& pass, IdType& id, Ctx& ctx )
	{
		std::string raw( f, l );
		if ( raw.size() >= 2 && ( raw[1] == 'X' || raw[1] == 'x' ) )
			raw = to_string( hex2int(raw.c_str()) );
		ctx.set_value( raw );
	}
} process_num_const;

struct process_symbol_t {

	template <typename It, typename IdType, typename pass_flag, typename Ctx>
	void operator()( It& f, It& l, pass_flag& pass, IdType& id, Ctx& ctx )
	{
		id = (IdType)(*f);
	}
} process_symbol;

struct process_external_code_t {

	template <typename It, typename IdType, typename pass_flag, typename Ctx>
	void operator()( It& f, It& l, pass_flag& pass, IdType& id, Ctx& ctx )
	{
		char e = 0;
		switch ( *(l-1) ) {
			case 0: pass = lex::pass_flags::pass_fail; return; // never happens
			case '*':
			case '/':
			case '@': e = *(l-1); break;
			case '<': e = '>';
		}
		
		if ( *(++l) == 0 ) {
			pass = lex::pass_flags::pass_fail;
			return;
		}
		
		for ( ; *(l+1) ; ++l )
			if ( *l == e && *(l+1) == '}' ) {
				ctx.set_value( std::string( f+2, l ) );
				l += 2;
				return;
			}
		
		pass = lex::pass_flags::pass_fail;
	}
} process_external_code;


template <typename L>
struct Lexer : lex::lexer<L>
{
	Lexer()
	{
		identifier = "[a-zA-Z_][0-9a-zA-Z_]*";
		quoted = "\\\"([^\\\"\\\\]|\\\\.)*\\\"";
		parameter = "\\$[a-zA-Z_][0-9a-zA-Z_]*|\\$[0-9]+";
		string_const = "'([^'\\\\]|\\\\.)*'";
		int_const = "[0-9]+";
		hex_const = "0[Xx][0-9A-Fa-f]+";
		dbl_const = "[0-9]+\\.[0-9]+";
		date_const = "[Tt]'[0-9][0-9][0-9][0-9]-[0-9][0-9]-[0-9][0-9]'";
		time_const = "[Tt]'[0-9][0-9][0-9][0-9]-[0-9][0-9]-[0-9][0-9] [0-9][0-9]:[0-9][0-9]:[0-9][0-9](\\.[0-9][0-9][0-9])?'";
		binstr_const = "[Bb]'[01]*'";
		hexstr_const = "[Hh]'[0-9A-Fa-f]*'";
		external_code = "\\{[\\*\\/\\@\\<]";

		this->self
			= identifier [ process_identifier ]
			| quoted [ process_quoted ]
			| parameter [ process_parameter ]
			| string_const [ process_string_const ]
			| int_const [ process_num_const ]
			| hex_const [ process_num_const ]
			| dbl_const [ process_num_const ]
			| date_const [ process_special_const ]
			| time_const [ process_special_const ]
			| binstr_const [ process_special_const ]
			| hexstr_const [ process_special_const ]
			| external_code [ process_external_code ]
			| lex::token_def<>("[\\^\\|\\+\\-\\*\\/\\%\\<\\>\\=]+") [ process_op_chars ]
			| lex::token_def<>("[,\\(\\)\\[\\]\\{\\}\\.;\\:\\@]") [ process_symbol ]
			| lex::token_def<>("[ \t\r\n]") [ lex::_pass = lex::pass_flags::pass_ignore ]
		;
	}
	
	lex::token_def<std::string> identifier;
	lex::token_def<std::string> quoted;
	lex::token_def<std::string> parameter;
	lex::token_def<std::string> string_const;
	lex::token_def<std::string> int_const;
	lex::token_def<std::string> hex_const;
	lex::token_def<std::string> dbl_const;
	lex::token_def<std::string> date_const;
	lex::token_def<std::string> time_const;
	lex::token_def<std::string> binstr_const;
	lex::token_def<std::string> hexstr_const;
	lex::token_def<std::string> external_code;
};

#define RETURN(val) { at_c<0>(ctx.attributes) = val; return; }

struct make_string_t {

	template <typename Attr, typename Ctx>
	void operator()( const Attr& attr, Ctx& ctx, bool& flag ) const
	{
		RETURN( to_string(attr) );
	}
} make_string;

struct make_funccall_t {

	template <typename Attr, typename Ctx>
	void operator()( const Attr& attr, Ctx& ctx, bool& flag ) const
	{
		expr::Function * n = new expr::Function( at_c<0>(attr) );
		boost::optional<NodeList> operands = at_c<2>(attr);
		if ( operands )
			n->operands = *operands;
		RETURN( NodePtr(n) );
	}
} make_funccall;

struct make_cast_t {

	template <typename Attr, typename Ctx>
	void operator()( const Attr& attr, Ctx& ctx, bool& flag ) const
	{
		DataType datatype = string_to_type( at_c<4>(attr) );
		expr::FuncCast * n = new expr::FuncCast( at_c<2>(attr), datatype );
		RETURN( NodePtr(n) );
	}
} make_cast;

struct make_between_t {

	template <typename Attr, typename Ctx>
	void operator()( const Attr& attr, Ctx& ctx, bool& flag ) const
	{
		expr::Function * n = new expr::Function( 3 );
		n->function = "BETWEEN";
		n->operands[0]= at_c<0>(ctx.attributes);
		n->operands[1]= at_c<1>(attr);
		n->operands[2]= at_c<3>(attr);
		RETURN( NodePtr(n) );
	}
} make_between;

struct make_unary_t {

	template <typename Attr, typename Ctx>
	void operator()( const Attr& attr, Ctx& ctx, bool& flag ) const
	{
		std::string oper = at_c<0>(attr);
		NodePtr operand = at_c<1>(attr);
		
		if ( oper == "-" ) {
			expr::Const * c = operand->cast<expr::Const>();
			if ( c && ( c->datatype == TYPE_INT || c->datatype == TYPE_LONG || c->datatype == TYPE_FLOAT || c->datatype == TYPE_DOUBLE ) ) {
				expr::Const * n = new expr::Const( *c );
				n->value = "-" + n->value;
				RETURN( NodePtr(n) );
			}
		}
		
		expr::Operation * n = new expr::Operation( oper, operand );
		RETURN( NodePtr(n) );
	}
} make_unary;

struct make_binary_t {

	template <typename Attr, typename Ctx>
	void operator()( const Attr& attr, Ctx& ctx, bool& flag ) const
	{
		if ( at_c<1>(attr).size() > 0 ) {
			NodePtr curr = (NodePtr) at_c<0>(attr);
			for ( unsigned i = 0 ; i < at_c<1>(attr).size() ; ++i ) {
				expr::Operation * n = new expr::Operation(
					at_c<0>( at_c<1>(attr)[i] ),
					curr,
					at_c<1>( at_c<1>(attr)[i] ) );
				curr = NodePtr( n );
			}
			RETURN( curr );
		} else
			RETURN( at_c<0>(attr) );
	}
} make_binary;

struct make_spec_binary_t {

	make_spec_binary_t( const std::string& func ) : func(func) {}
	
	template <typename Attr, typename Ctx>
	void operator()( const Attr& attr, Ctx& ctx, bool& flag ) const
	{
		expr::Operation * f = new expr::Operation(func, at_c<0>(ctx.attributes), at_c<1>(attr));
		RETURN( NodePtr(f) );
	}
	
	std::string func;

} const make_infunc("IN"), make_likefunc("LIKE");

struct make_in_values_t {
	template <typename Attr, typename Ctx>
	void operator()( const Attr& attr, Ctx& ctx, bool& flag ) const
	{
		NodeList values = at_c<2>(attr);
		expr::InValues * f = new expr::InValues( at_c<0>(ctx.attributes) );
		f->operands.insert( f->operands.end(), values.begin(), values.end() );
		RETURN( NodePtr(f) );
	}
} make_in_values;

struct make_in_select_t {
	template <typename Attr, typename Ctx>
	void operator()( const Attr& attr, Ctx& ctx, bool& flag ) const
	{
		expr::InSelect * f = new expr::InSelect( at_c<0>(ctx.attributes) );
		f->subselect = at_c<2>(attr);
		RETURN( NodePtr(f) );
	}
} make_in_select;

struct make_case_t {

	template <typename Attr, typename Ctx>
	void operator()( const Attr& attr, Ctx& ctx, bool& flag ) const
	{
		NodeList operands;
		boost::optional<NodePtr> ctrlarg = at_c<1>(attr);
		if ( ctrlarg )
			operands.push_back( *ctrlarg );
		else
			operands.push_back( NodePtr(new expr::Const(true)) );
		
		for ( unsigned i = 0 ; i < at_c<2>(attr).size() ; ++i ) {
			operands.push_back( at_c<1>(at_c<2>(attr)[i]) );
			operands.push_back( at_c<3>(at_c<2>(attr)[i]) );
		}
		
		auto elsearg = at_c<3>(attr);
		if ( elsearg )
			operands.push_back( at_c<1>(*elsearg) );
		
		RETURN( NodePtr( new expr::FuncCase(operands) ) );
	}
	
} make_case;

struct make_prop_null_t {

	template <typename Attr, typename Ctx>
	void operator()( const Attr& attr, Ctx& ctx, bool& flag ) const
	{
		if ( at_c<1>(attr).size() > 0 ) {
			NodePtr curr = (NodePtr) at_c<0>(attr);
			for ( unsigned i = 0 ; i < at_c<1>(attr).size() ; ++i ) {
				curr = NodePtr( new expr::Operation( "IS NULL", curr ) );
				if ( at_c<1>( at_c<1>(attr)[i] ) ) {
					curr = NodePtr( new expr::Operation( "NOT", curr ) );
				}
			}
			RETURN( curr );
		} else
			RETURN( at_c<0>(attr) );
	}
} make_prop_null;

struct make_join_t {

	template <typename Attr, typename Ctx>
	void operator()( const Attr& attr, Ctx& ctx, bool& flag ) const
	{
		if ( at_c<1>(attr).size() > 0 ) {
			NodePtr curr = at_c<0>(attr);
			for ( unsigned i = 0 ; i < at_c<1>(attr).size() ; ++i ) {
				boost::optional<qep::Join::JoinType> joinType = at_c<1>( at_c<1>(attr)[i] );
				if (!joinType)
					joinType.reset( qep::Join::INNER );
				qep::Join * n = new qep::Join(
					*joinType,
					curr,
					at_c<4>( at_c<1>(attr)[i] )
				);
				n->explicitJoin = true;
				n->condition = at_c<6>( at_c<1>(attr)[i] );
				
				curr = NodePtr( n );
				
				boost::optional<std::string> lmethod = at_c<0>( at_c<1>(attr)[i] );
				boost::optional<std::string> rmethod = at_c<3>( at_c<1>(attr)[i] );
				if ( lmethod && rmethod )
					throw err::Error( err::Error::SYNTAX, "multiple methods per operation are not allowed", *lmethod + ", " + *rmethod );
				if ( lmethod )
					n->setJoinMethod( 'l', *lmethod );
				if ( rmethod )
					n->setJoinMethod( 'r', *rmethod );
			}
			RETURN( curr );
		} else
			RETURN( at_c<0>(attr) );
	}
} make_join;

struct make_namepath_t {

	template <typename Attr, typename Ctx>
	void operator()( const Attr& attr, Ctx& ctx, bool& flag ) const
	{
		StringList result;
		auto v = at_c<1>(attr);
		for ( int i = v.size()-1 ; i >= 0 ; --i )
			result.push_back( at_c<1>(v[i]) );
		result.push_back( at_c<0>(attr) );
		RETURN( result );
	}
} make_namepath;

struct make_attrref_t {

	template <typename Attr, typename Ctx>
	void operator()( const Attr& attr, Ctx& ctx, bool& flag ) const
	{
		expr::AttributeRef * n = new expr::AttributeRef;
		unsigned s = at_c<0>(attr).size();
		n->colref.resize( s + 1 );
		n->colref[0] = at_c<1>(attr);
		for ( unsigned i = 1 ; i <= s ; ++i )
			n->colref[i] = at_c<0>(at_c<0>(attr)[s-i]);
		if (n->colref[0] != "*")
			n->alias = n->colref[0];
		RETURN( NodePtr(n) );
	}
} make_attrref;

struct make_relpath_t {

	template <typename Attr, typename Ctx>
	void operator()( const Attr& attr, Ctx& ctx, bool& flag ) const
	{
		std::string result = attr[0];
		for ( unsigned i = 1 ; i < attr.size() ; ++i )
			result += "." + attr[i];
		RETURN( result );
	}
} make_relpath;

struct make_relref_t {

	make_relref_t( StringList& usedNames ) : usedNames( usedNames ) {}
	
	template <typename Attr, typename Ctx>
	void operator()( const Attr& attr, Ctx& ctx, bool& flag ) const
	{
		std::string name = at_c<0>(attr);
		usedNames.push_back( name );
		
		qep::TableRef * n = new qep::TableRef( name );
		boost::optional<NodeList> args = at_c<1>(attr);
		if ( args ) n->args = *args;
		boost::optional<std::string> alias = at_c<2>(attr);
		if ( alias ) n->alias = *alias;
		RETURN( NodePtr(n) );
	}
	
	StringList& usedNames;
};

struct make_actref_t {

	make_actref_t( StringList& usedNames ) : usedNames( usedNames ) {}
	
	template <typename Attr, typename Ctx>
	void operator()( const Attr& attr, Ctx& ctx, bool& flag ) const
	{
		std::string name = at_c<1>(attr);
		usedNames.push_back( name );
		
		qep::ActionRef * n = new qep::ActionRef( name );
		boost::optional<NodeList> args = at_c<2>(attr);
		if ( args ) n->args = *args;
		RETURN( NodePtr(n) );
	}
	
	StringList& usedNames;
};

struct make_nested_t {

	template <typename Attr, typename Ctx>
	void operator()( const Attr& attr, Ctx& ctx, bool& flag ) const
	{
		qep::Nested * n = new qep::Nested( at_c<1>(attr) );
		n->alias = at_c<3>(attr);
		RETURN( NodePtr(n) );
	}
} make_nested;

struct make_const_kw_t {

	template <typename Attr, typename Ctx>
	void operator()( const Attr& attr, Ctx& ctx, bool& flag ) const
	{
		Keyword kw = (Keyword) attr;
		expr::Const * n;
		switch ( kw ) {
			case KW_NULL:  n = new expr::Const;        break;
			case KW_TRUE:  n = new expr::Const(true);  break;
			case KW_FALSE: n = new expr::Const(false); break;
		}
		RETURN( NodePtr(n) );
	}
} make_const_kw;

struct make_const_t {

	template <typename Attr, typename Ctx>
	void operator()( const Attr& attr, Ctx& ctx, bool& flag ) const
	{
		expr::Const * n = new expr::Const(attr);
		RETURN( NodePtr(n) );
	}
} make_const;

struct make_num_const_t {

	make_num_const_t( DataType datatype ) : datatype( datatype ) {}
	
	template <typename Attr, typename Ctx>
	void operator()( const Attr& attr, Ctx& ctx, bool& flag ) const
	{
		DataType t = datatype;
		if ( datatype == TYPE_LONG ) {
			long long v = atoll( attr.c_str() );
			if ( v <= TYPE_INT_MAX )
				t = TYPE_INT;
		}
		
		expr::Const * n = new expr::Const(attr, t);
		RETURN( NodePtr(n) );
	}
	
	DataType datatype;
};

make_num_const_t make_int_const( TYPE_INT );
make_num_const_t make_lng_const( TYPE_LONG );
make_num_const_t make_dbl_const( TYPE_DOUBLE );

struct make_array_t {

	template <typename Attr, typename Ctx>
	void operator()( const Attr& attr, Ctx& ctx, bool& flag ) const
	{
		expr::Function * f = new expr::Function( "#ARRAY", at_c<1>(attr) );
		RETURN( NodePtr(f) );
	}
} make_array;

struct make_dictionary_t {

	template <typename Attr, typename Ctx>
	void operator()( const Attr& attr, Ctx& ctx, bool& flag ) const
	{
		auto kvpairs = at_c<1>(attr);
		expr::Function * f = new expr::Function( "#DICTIONARY", kvpairs.size() * 2 );
		for ( unsigned i = 0 ; i < kvpairs.size() ; ++i ) {
			f->operands[2*i]   = kvpairs[i][0];
			f->operands[2*i+1] = kvpairs[i][1];
		}
		RETURN( NodePtr(f) );
	}
} make_dictionary;

struct make_deref_t {

	make_deref_t( const std::string& func ) : func(func) {}
	
	template <typename Attr, typename Ctx>
	void operator()( const Attr& attr, Ctx& ctx, bool& flag ) const
	{
		expr::Function * f = new expr::Function( func );
		f->operands.push_back( at_c<0>(ctx.attributes) );
		if ( func == "@ARRAY" )
			f->operands.push_back( NodePtr( new expr::Const(attr, TYPE_INT) ) );
		else
			f->operands.push_back( NodePtr( new expr::Const(attr) ) );
		RETURN( NodePtr(f) );
	}
	
	std::string func;
};

const make_deref_t make_deref_array("@ARRAY");
const make_deref_t make_deref_dictionary("@DICTIONARY");
const make_deref_t make_deref_column("@COLUMN");

struct make_spec_const_t {

	make_spec_const_t( DataType datatype ) : datatype(datatype) {}
	
	template <typename Attr, typename Ctx>
	void operator()( const Attr& attr, Ctx& ctx, bool& flag ) const
	{
		expr::Const * n = new expr::Const(attr, datatype);
		RETURN( NodePtr(n) );
	}
	
	DataType datatype;
};
make_spec_const_t make_date_const(TYPE_DATE);
make_spec_const_t make_time_const(TYPE_TIME);
make_spec_const_t make_binstr_const(TYPE_BITARR);
make_spec_const_t make_hexstr_const(TYPE_BINARY);

struct make_param_t {

	template <typename Attr, typename Ctx>
	void operator()( const Attr& attr, Ctx& ctx, bool& flag ) const
	{
		expr::Param * n = new expr::Param();
		n->name = attr;
		RETURN( NodePtr(n) );
	}
} make_param;

struct make_expr_alias_t {

	template <typename Attr, typename Ctx>
	void operator()( const Attr& attr, Ctx& ctx, bool& flag ) const
	{
		NodePtr n = at_c<0>(attr);
		auto alias = at_c<1>(attr);
		if ( alias ) {
			expr::Expression * e = n->cast< expr::Expression >();
			e->alias = at_c<1>(*alias);
		}
		RETURN( n );
	}
} make_expr_alias;

struct make_expr_order_t {

	template <typename Attr, typename Ctx>
	void operator()( const Attr& attr, Ctx& ctx, bool& flag ) const
	{
		NodePtr n = at_c<0>(attr);
		auto order = at_c<1>(attr);
		if ( order ) {
			expr::Expression * e = n->cast< expr::Expression >();
			e->order = *order;
		}
		RETURN( n );
	}
} make_expr_order;

struct make_param_def_t {

	template <typename Attr, typename Ctx>
	void operator()( const Attr& attr, Ctx& ctx, bool& flag ) const
	{
		ParamDef p;
		auto namepath = at_c<0>(attr);
		if ( namepath )
			p.path = at_c<0>(*namepath);
		p.name = at_c<1>(attr);
		p.datatype = string_to_type( at_c<2>(attr) );
		RETURN( p );
	}
} make_param_def;

struct make_referencing_t {

	make_referencing_t( StringList& usedNames ) : usedNames( usedNames ) {}
	
	template <typename Attr, typename Ctx>
	void operator()( const Attr& attr, Ctx& ctx, bool& flag ) const
	{
		StringList refs = at_c<1>(attr);
		for ( unsigned i = 0 ; i < refs.size() ; ++i )
			usedNames.push_back( refs[i] );
		
		RETURN( refs );
	}
	
	StringList& usedNames;
};

struct make_joinedon_t {

	template <typename Attr, typename Ctx>
	void operator()( const Attr& attr, Ctx& ctx, bool& flag ) const
	{
		StringList joinedon = at_c<2>(attr);
		
		auto outerClause = at_c<3>(attr);
		if ( outerClause )
			joinedon.push_back( at_c<3>( *outerClause ) );
		else
			joinedon.push_back( "outer" );
		
		RETURN( joinedon );
	}
} make_joinedon;

struct make_signature_t {

	template <typename Attr, typename Ctx>
	void operator()( const Attr& attr, Ctx& ctx, bool& flag ) const
	{
		stmt::NamedExprPtr s ( new stmt::NamedExpr );
		s->exprType = stmt::NamedExpr::TBL_NATIVE;
		s->name = at_c<0>(attr);
		
		if ( at_c<2>(attr) )
			s->signature = *at_c<2>(attr);
		
		if ( at_c<3>(attr) && at_c<5>(attr) ) {
			flag = false;
			return;
		}
		
		boost::optional<StringList> references = at_c<3>(attr) ? at_c<3>(attr) : at_c<5>(attr);
		if (references)
			s->references = *references;
		
		boost::optional< std::vector<ParamDef> > params = at_c<4>(attr);
		if (params)
			s->params = *params;
		
		boost::optional<StringList> joinedon = at_c<6>(attr);
		if ( joinedon )
			s->joinedon = *joinedon;
		
		boost::optional<std::string> datastore = at_c<8>(attr);
		if (datastore)
			s->datastore = *datastore;
		
		RETURN( s );
	}
} make_signature;

struct make_named_expr_nat_t {

	template <typename Attr, typename Ctx>
	void operator()( const Attr& attr, Ctx& ctx, bool& flag ) const
	{
		stmt::NamedExprPtr s = at_c<0>(ctx.attributes);
		
		if ( s->datastore == "" )
			s->datastore = "python";
		
		qep::Native * n = new qep::Native;
		n->datastore = s->datastore;
		n->code = attr;
		n->params = s->params;
		n->signature = s->signature;
		n->joinedon = s->joinedon;
		if ( s->joinedon.size() > 1 ) {
			s->references.push_back( s->joinedon.back() );
		}
		n->references = s->references;
		
		s->exprType = s->signature.size() ? stmt::NamedExpr::TBL_NATIVE : stmt::NamedExpr::ACT_NATIVE;
		s->plan = NodePtr(n);
		
		RETURN( s );
	}
} make_named_expr_nat;

struct make_named_expr_sql_t {

	template <typename Attr, typename Ctx>
	void operator()( const Attr& attr, Ctx& ctx, bool& flag ) const
	{
		stmt::NamedExprPtr s = at_c<0>(ctx.attributes);

		s->exprType = s->signature.size() ? stmt::NamedExpr::TBL_SQL : stmt::NamedExpr::ACT_SQL;
		s->plan = at_c<1>(attr);
		
		RETURN( s );
	}
} make_named_expr_sql;

struct make_select_stmt_t {

	template <typename Attr, typename Ctx>
	void operator()( const Attr& attr, Ctx& ctx, bool& flag ) const
	{
		stmt::Select * n = new stmt::Select;
		n->distinct = (bool) at_c<1>(attr);
		n->selectList = at_c<2>(attr);

		boost::optional<NodeList> from_clause = at_c<3>(attr);
		if ( from_clause ) n->fromList = *from_clause;

		boost::optional<NodePtr> where_clause = at_c<4>(attr);
		if ( where_clause ) n->whereClause = *where_clause;

		boost::optional<NodeList> group_clause = at_c<5>(attr);
		if ( group_clause ) n->groupList = *group_clause;

		boost::optional<NodePtr> having_clause = at_c<6>(attr);
		if ( having_clause ) n->havingClause = *having_clause;

		RETURN( NodePtr(n) );
	}
} make_select_stmt;

struct make_insert_stmt_t {

	template <typename Attr, typename Ctx>
	void operator()( const Attr& attr, Ctx& ctx, bool& flag ) const
	{
		std::string targetTbl = at_c<3>(attr);
		NodeList targetList = at_c<5>(attr);
		
		auto sourceTbl = at_c<1>(attr);
		auto valuesList = at_c<7>(attr);
		
		if ( (bool)sourceTbl == (bool)valuesList )
			throw err::Error( err::Error::SYNTAX, "invalid INSERT statement", "" );
		
		stmt::Select * source = new stmt::Select;
		source->distinct = false;
		if ( sourceTbl ) {
			expr::AttributeRef * star = new expr::AttributeRef;
			star->colref.push_back("*");
			source->selectList.push_back( NodePtr(star) );
			source->fromList.push_back( *sourceTbl );
		} else {
			source->selectList = at_c<2>( *valuesList );
		}
		
		stmt::Select * target = new stmt::Select;
		target->distinct = false;
		target->selectList = targetList;
		target->fromList.push_back( NodePtr( new qep::TableRef(targetTbl) ) );
		
		stmt::Insert * n = new stmt::Insert;
		n->source = NodePtr(source);
		n->target = NodePtr(target);
		
		RETURN( NodePtr(n) );
	}
} make_insert_stmt;

struct make_update_stmt_t {

	template <typename Attr, typename Ctx>
	void operator()( const Attr& attr, Ctx& ctx, bool& flag ) const
	{
		std::string targetTbl = at_c<1>(attr);
		std::vector<NodeList> updateList = at_c<3>(attr);
		boost::optional<NodePtr> whereClause = at_c<4>(attr);
		
		stmt::Select * source = new stmt::Select;
		source->distinct = false;
		
		stmt::Select * target = new stmt::Select;
		target->distinct = false;
		
		for ( unsigned i = 0 ; i < updateList.size() ; ++i ) {
			target->selectList.push_back( updateList[i][0] );
			source->selectList.push_back( updateList[i][1] );
		}
		
		target->fromList.push_back( NodePtr( new qep::TableRef(targetTbl) ) );
		if ( whereClause )
			target->whereClause = *whereClause;
		
		stmt::Update * n = new stmt::Update;
		n->source = NodePtr(source);
		n->target = NodePtr(target);
		
		RETURN( NodePtr(n) );
	}
} make_update_stmt;

struct make_pair_t {

	template <typename Attr, typename Ctx>
	void operator()( const Attr& attr, Ctx& ctx, bool& flag ) const
	{
		NodeList pair;
		pair.push_back( at_c<0>(attr) );
		pair.push_back( at_c<2>(attr) );
		RETURN( pair );
	}
};

make_pair_t make_update_set;
make_pair_t make_keyvalue;

struct make_delete_stmt_t {

	template <typename Attr, typename Ctx>
	void operator()( const Attr& attr, Ctx& ctx, bool& flag ) const
	{
		std::string targetTbl = at_c<2>(attr);
		boost::optional<NodePtr> whereClause = at_c<3>(attr);
		
		stmt::Select * target = new stmt::Select;
		target->distinct = false;
		target->fromList.push_back( NodePtr( new qep::TableRef(targetTbl) ) );
		if ( whereClause )
			target->whereClause = *whereClause;
		
		stmt::Delete * n = new stmt::Delete;
		n->target = NodePtr(target);
		
		RETURN( NodePtr(n) );
	}
} make_delete_stmt;

struct make_dql_t {

	template <typename Attr, typename Ctx>
	void operator()( const Attr& attr, Ctx& ctx, bool& flag ) const
	{
		NodePtr curr = at_c<0>(attr);
		for ( unsigned i = 0 ; i < at_c<1>(attr).size() ; ++i ) {
			stmt::Union * n = new stmt::Union(
				curr,
				at_c<2>( at_c<1>(attr)[i] )
			);
			n->distinct = !at_c<1>( at_c<1>(attr)[i] );
			curr = NodePtr( n );
		}
		
		stmt::Statement * s = curr->cast<stmt::Statement>();
		if ( s ) {
			auto orderList = at_c<2>(attr);
			if ( orderList )
				s->orderList = *orderList;
			
			auto limit = at_c<3>(attr);
			if ( limit )
				s->limit = *limit;
		}
		RETURN( curr );
	}
} make_dql;

struct make_dml_t {

	template <typename Attr, typename Ctx>
	void operator()( const Attr& attr, Ctx& ctx, bool& flag ) const
	{
		stmt::Execute * n = new stmt::Execute;
		n->operands = attr;
		RETURN( NodePtr(n) );
	}
} make_dml;

struct make_ddl_t {

	make_ddl_t( stmt::DDL::Type ddlType ) : ddlType(ddlType) {}
	
	template <typename Attr, typename Ctx>
	void operator()( const Attr& attr, Ctx& ctx, bool& flag ) const
	{
		stmt::DDL * n = new stmt::DDL;
		n->type = ddlType;
		n->name = attr;
		RETURN( NodePtr(n) );
	}
	
	stmt::DDL::Type ddlType;
};

make_ddl_t make_create( stmt::DDL::CREATE );
make_ddl_t make_drop( stmt::DDL::DROP );

struct make_stmt_t {

	make_stmt_t( StringList& usedNames ) : usedNames( usedNames ) {}
	
	template <typename Attr, typename Ctx>
	void operator()( const Attr& attr, Ctx& ctx, bool& flag ) const
	{
		auto pre_stmt = at_c<0>(attr);
		auto post_stmt = at_c<2>(attr);
		
		if ( !pre_stmt && !post_stmt )
			throw err::Error( err::Error::SYNTAX, "missing main statement", "" );
		if ( pre_stmt && post_stmt )
			throw err::Error( err::Error::SYNTAX, "multiple main statements", "" );
		
		stmt::Query * n = new stmt::Query;
		n->plan = pre_stmt ? *pre_stmt : *post_stmt;

		auto named_exprs = at_c<1>(attr);
		if ( named_exprs )
			n->exprs = *named_exprs;
		
		n->disablePushdown = (bool) at_c<3>(attr);
		
		n->usedNames = usedNames;
		RETURN( NodePtr(n) );
	}
	
	StringList& usedNames;
};

template <typename Iterator>
struct Grammar : qi::grammar<Iterator, NodePtr()>
{
	template <typename TokenDef>
	Grammar( TokenDef const& tok ) : Grammar::base_type(start),
			make_stmt( usedNames ),
			make_relref( usedNames ),
			make_actref( usedNames ),
			make_referencing( usedNames )
	{
		ident    %= tok.identifier | tok.quoted;
		str_list %= ident % qi::token(',');
		
		inv_oper %= qi::token(OP_MINUS);
		mul_oper %= qi::token(OP_MULT)
		          | qi::token(OP_DIV);
		add_oper %= qi::token(OP_PLUS)
		          | qi::token(OP_MINUS)
		          | qi::token(OP_CONCAT);
		cmp_oper %= qi::token(OP_EQ)
		          | qi::token(OP_NEQ)
		          | qi::token(OP_LT)
		          | qi::token(OP_LTE)
		          | qi::token(OP_GT)
		          | qi::token(OP_GTE);
		not_oper  = qi::token(KW_NOT)    [ _val = "NOT" ];
		and_oper  = qi::token(KW_AND)    [ _val = "AND" ];
		xor_oper  = qi::token(KW_OR)     [ _val = "OR" ]
		          | qi::token(KW_XOR)    [ _val = "XOR" ];
		
		const_kw  = qi::token(KW_NULL)  [ _val = KW_NULL ]
		          | qi::token(KW_TRUE)  [ _val = KW_TRUE ]
		          | qi::token(KW_FALSE) [ _val = KW_FALSE ];
		
		name_or_num = ident [ _val = _1 ] | tok.int_const [ _val = _1 ];
		name_path   = (ident >> *( qi::token('.') >> name_or_num )) [ make_namepath ];
		
		name_or_all = ident [ _val = _1 ] | qi::token(OP_MULT) [ _val = "*" ];
		mdbql_attr  = (*(ident >> qi::token('.')) >> name_or_all) [ make_attrref ];
		mdbql_param = tok.parameter    [ make_param ];
		mdbql_const = const_kw         [ make_const_kw ]
		            | tok.string_const [ make_const ]
		            | tok.int_const    [ make_lng_const ]
		            | tok.hex_const    [ make_lng_const ]
		            | tok.dbl_const    [ make_dbl_const ]
		            | tok.date_const   [ make_date_const ]
		            | tok.time_const   [ make_time_const ]
		            | tok.binstr_const [ make_binstr_const ]
		            | tok.hexstr_const [ make_hexstr_const ];
		
		operand    %= mdbql_attr | mdbql_param | mdbql_const;
		
		exprnode    = operand[ _val = _1 ] | ( qi::token('(') >> expression[ _val = _1 ] >> qi::token(')') );
		
		funccall    = (
		                (ident >> qi::token('(') >> -exprlist >> qi::token(')')) [ make_funccall ]
		                | exprnode [ _val = _1 ]
		              ) >> *(
		                        qi::token('[') >> (tok.int_const [ make_deref_array ] | tok.string_const [ make_deref_dictionary ]) >> qi::token(']')
		                      | qi::token('.') >> ident [ make_deref_column ]
		                    )
		            | (qi::token(KW_CASE) >> -expression >> +(qi::token(KW_WHEN) >> expression >> qi::token(KW_THEN) >> expression ) >> -(qi::token(KW_ELSE) >> expression) >> qi::token(KW_END)) [ make_case ]
		            | (qi::token(KW_CAST) >> qi::token('(') >> expression >> qi::token(KW_AS) >> tok.identifier >> qi::token(')')) [ make_cast ]
		            | (qi::token('[') >> exprlist >> qi::token(']')) [ make_array ]
		            | (qi::token('{') >> kvlist >> qi::token('}')) [ make_dictionary ]
		            ;
		factor      = (inv_oper >> funccall)                [ make_unary  ] | funccall    [ _val = _1 ];
		term        = (factor >> *(mul_oper >> factor))     [ make_binary ];
		mathexp     = (term >> *(add_oper >> term))         [ make_binary ];
		sqlexp      = mathexp [ _val = _1 ] >> -(
		                  (qi::token(KW_IN) >> qi::token('(') >> select_stmt >> qi::token(')')) [ make_in_select ]
		                | (qi::token(KW_IN) >> qi::token('(') >> exprlist >> qi::token(')'))    [ make_in_values ]
		                | (qi::token(KW_IN) >> mathexp)                                         [ make_infunc ]
		                | (qi::token(KW_LIKE) >> mathexp)                                       [ make_likefunc ]
		                | (qi::token(KW_BETWEEN) >> mathexp >> qi::token(KW_AND) >> mathexp)    [ make_between ]
		                );
		comparison  = (sqlexp >> *(cmp_oper >> sqlexp))       [ make_binary ];
		proposition = (comparison >> *(qi::token(KW_IS) >> -qi::token(KW_NOT) >> qi::token(KW_NULL)) ) [ make_prop_null ];
		conjunct    = (not_oper >> proposition)             [ make_unary  ] | proposition [ _val = _1 ];
		disjunct    = (conjunct >> *(and_oper >> conjunct)) [ make_binary ];
		expression  = (disjunct >> *(xor_oper >> disjunct)) [ make_binary ];
		
		expralias   = (expression >> -(qi::token(KW_AS) >> ident)) [ make_expr_alias ];
		selectlist %= expralias % qi::token(',');
		
		order_dir   = qi::token(KW_ASC)  [ _val = expr::Expression::ORDER_ASC ]
		            | qi::token(KW_DESC) [ _val = expr::Expression::ORDER_DESC ];
		exprorder   = (expression >> -order_dir) [ make_expr_order ];
		orderlist  %= exprorder % qi::token(',');
		
		exprlist    %= expression % qi::token(',');
		callargs    = qi::token('(') >> exprlist [ _val = _1 ] >> qi::token(')');
		keyvalue    = (mdbql_const >> qi::token(':') >> expression) [ make_keyvalue ];
		kvlist     %= keyvalue % qi::token(',');
		
		rel_path      = (ident % qi::token('.')) [ make_relpath ];
		mdbql_rel     = (rel_path >> -callargs >> -(ident >> !qi::lit('('))) [ make_relref ];
		join_nested   = ( qi::token('(') >> dql_stmt[ _val = _1 ] >> qi::token(')') >> ident ) [ make_nested ];
		join_exprnode = mdbql_rel[ _val = _1 ] | join_nested[ _val = _1 ] | ( qi::token('(') >> join_expr[ _val = _1 ] >> qi::token(')') );
		join_type     = qi::token(KW_INNER) [ _val = qep::Join::INNER ]
		              | qi::token(KW_FULL)  [ _val = qep::Join::FULL ]
		              | qi::token(KW_CROSS) [ _val = qep::Join::CROSS ]
		              | ( qi::token(KW_LEFT) >> -qi::token(KW_OUTER) )  [ _val = qep::Join::LEFT ]
		              | ( qi::token(KW_RIGHT) >> -qi::token(KW_OUTER) ) [ _val = qep::Join::RIGHT ];
		join_method   = qi::token(KW_BIND) [ _val = "bind" ];
		join_expr     = (join_exprnode >> *(-join_method >> -join_type >> qi::token(KW_JOIN) >> -join_method >> join_exprnode >> qi::token(KW_ON) >> expression)) [ make_join ];
		join_exprlist = join_expr % qi::token(',');
		
		attr_def      = (-(name_path >> qi::token(KW_AS)) >> ident >> tok.identifier) [ make_param_def ];
		attr_defs    %= attr_def % qi::token(',');
		referencing   = (qi::token(KW_REFERENCING) >> str_list) [ make_referencing ];
		withparams    = qi::token(KW_WITHPARAMS) >> attr_defs [ _val = _1 ];
		joinedon      = (qi::token(KW_JOINED) >> qi::token(KW_ON) >> str_list >> -(qi::token(KW_REFERENCING) >> qi::token(KW_OUTER) >> qi::token(KW_AS) >> ident)) [ make_joinedon ];
		datastore     = qi::token('@') >> ident [ _val = _1 ];
		signature     = (tok.identifier >> qi::token('(') >> -attr_defs >> -referencing >> -withparams >> -referencing >> -joinedon >> qi::token(')') >> -datastore) [ make_signature ];
		named_expr    = signature [ _val = _1 ] >> qi::token(OP_EQ) >> (
		                    tok.external_code                                [ make_named_expr_nat ]
		                  | ( qi::token('(') >> sql_stmt >> qi::token(')') ) [ make_named_expr_sql ]
		                );
		named_exprs  %= *named_expr;
		
		where_clause  = qi::token(KW_WHERE) >> expression [ _val = _1 ];
		from_clause   = qi::token(KW_FROM) >> join_exprlist [ _val = _1 ];
		group_clause  = qi::token(KW_GROUP) >> qi::token(KW_BY) >> exprlist [ _val = _1 ];
		having_clause = qi::token(KW_HAVING) >> expression [ _val = _1 ];
		order_clause  = qi::token(KW_ORDER) >> qi::token(KW_BY) >> orderlist[ _val = _1 ];
		limit_clause  = qi::token(KW_LIMIT) >> ( tok.int_const [ make_lng_const ] | tok.parameter [ make_param ] );
		select_stmt   = (qi::token(KW_SELECT) >> -qi::token(KW_DISTINCT) >> selectlist >> -from_clause >> -where_clause >> -group_clause >> -having_clause) [ make_select_stmt ];
		union_exprnode= select_stmt[ _val = _1 ] | ( qi::token('(') >> dql_stmt[ _val = _1 ] >> qi::token(')') );
		dql_stmt      = (union_exprnode >> *(qi::token(KW_UNION) >> -qi::token(KW_ALL) >> union_exprnode) >> -order_clause >> -limit_clause) [ make_dql ];
		
		update_set    = (mdbql_attr >> qi::token(OP_EQ) >> expression) [ make_update_set ];
		update_list  %= update_set % qi::token(',');
		insert_stmt   = (qi::token(KW_INSERT) >> -mdbql_rel >> qi::token(KW_INTO) >> rel_path >> qi::token('(') >> exprlist >> qi::token(')') >> -(qi::token(KW_VALUES) >> qi::token('(') >> exprlist >> qi::token(')'))) [ make_insert_stmt ];
		update_stmt   = (qi::token(KW_UPDATE) >> rel_path >> qi::token(KW_SET) >> update_list >> -where_clause) [ make_update_stmt ];
		delete_stmt   = (qi::token(KW_DELETE) >> qi::token(KW_FROM) >> rel_path >> -where_clause) [ make_delete_stmt ];
		dml_stmt     %= insert_stmt | update_stmt | delete_stmt;
		
		sql_stmt     %= dql_stmt | dml_stmt;
		
		mdbql_act     = (qi::token(KW_EXECUTE) >> tok.identifier >> -callargs) [ make_actref ];
		exec_stmt     = (+mdbql_act) [ make_dml ];
		
		ddl_stmt      = (qi::token(KW_CREATE) >> tok.identifier [ make_create ])
		             || (qi::token(KW_DROP) >> tok.identifier [ make_drop ]);
		
		stmt         %= dql_stmt | exec_stmt | ddl_stmt;
		
		start         = (-stmt >> -named_exprs >> -stmt >> -qi::token(KW_NOPUSHDOWN) >> -qi::token(';')) [ make_stmt ];
	}

private:
	
	qi::rule<Iterator, NodePtr()> start;
	qi::rule<Iterator, NodePtr()> stmt;
	qi::rule<Iterator, NodePtr()> sql_stmt;
	qi::rule<Iterator, NodePtr()> dql_stmt;
	qi::rule<Iterator, NodePtr()> dml_stmt;
	qi::rule<Iterator, NodePtr()> ddl_stmt;
	qi::rule<Iterator, NodePtr()> exec_stmt;
	qi::rule<Iterator, NodePtr()> select_stmt;
	qi::rule<Iterator, NodeList()> from_clause;
	qi::rule<Iterator, NodePtr()> where_clause;
	qi::rule<Iterator, NodeList()> group_clause;
	qi::rule<Iterator, NodePtr()> having_clause;
	qi::rule<Iterator, NodeList()> order_clause;
	qi::rule<Iterator, NodePtr()> limit_clause;
	
	qi::rule<Iterator, NodePtr()> insert_stmt;
	qi::rule<Iterator, NodePtr()> update_stmt;
	qi::rule<Iterator, NodePtr()> delete_stmt;
	
	qi::rule<Iterator, NodeList()> update_set;
	qi::rule<Iterator, std::vector<NodeList>()> update_list;
	
	qi::rule<Iterator, StringList()> name_path;
	qi::rule<Iterator, ParamDef()> attr_def;
	qi::rule<Iterator, std::vector<ParamDef>()> attr_defs;
	qi::rule<Iterator, std::vector<ParamDef>()> withparams;
	qi::rule<Iterator, StringList()> referencing;
	qi::rule<Iterator, StringList()> joinedon;
	qi::rule<Iterator, std::string()> datastore;
	qi::rule<Iterator, stmt::NamedExprPtr()> signature;
	qi::rule<Iterator, stmt::NamedExprPtr()> named_expr;
	qi::rule<Iterator, stmt::ExprList()> named_exprs;
	
	qi::rule<Iterator, std::string()> rel_path;
	qi::rule<Iterator, NodePtr()> mdbql_rel;
	qi::rule<Iterator, NodePtr()> mdbql_act;
	qi::rule<Iterator, NodePtr()> join_nested;
	qi::rule<Iterator, NodePtr()> join_exprnode;
	qi::rule<Iterator, NodePtr()> join_expr;
	qi::rule<Iterator, NodeList()> join_exprlist;
	qi::rule<Iterator, NodePtr()> union_exprnode;
	
	qi::rule<Iterator, std::string()> name_or_all;
	qi::rule<Iterator, std::string()> name_or_num;
	qi::rule<Iterator, Keyword()> const_kw;
	
	qi::rule<Iterator, NodePtr()> mdbql_attr;
	qi::rule<Iterator, NodePtr()> mdbql_param;
	qi::rule<Iterator, NodePtr()> mdbql_const;
	qi::rule<Iterator, NodePtr()> mdbql_function;
	qi::rule<Iterator, NodePtr()> operand;
	
	qi::rule<Iterator, NodePtr()> exprnode;
	qi::rule<Iterator, NodePtr()> funccall;
	qi::rule<Iterator, NodePtr()> factor;
	qi::rule<Iterator, NodePtr()> term;
	qi::rule<Iterator, NodePtr()> mathexp;
	qi::rule<Iterator, NodePtr()> sqlexp;
	qi::rule<Iterator, NodePtr()> comparison;
	qi::rule<Iterator, NodePtr()> proposition;
	qi::rule<Iterator, NodePtr()> conjunct;
	qi::rule<Iterator, NodePtr()> disjunct;
	qi::rule<Iterator, NodePtr()> expression;
	qi::rule<Iterator, NodePtr()> expralias;
	qi::rule<Iterator, NodeList()> selectlist;
	qi::rule<Iterator, NodePtr()> exprorder;
	qi::rule<Iterator, NodeList()> orderlist;
	qi::rule<Iterator, NodeList()> exprlist;
	qi::rule<Iterator, NodeList()> callargs;
	qi::rule<Iterator, NodeList()> keyvalue;
	qi::rule<Iterator, std::vector<NodeList>()> kvlist;
	
	qi::rule<Iterator, expr::Expression::Order()> order_dir;
	qi::rule<Iterator, qep::Join::JoinType()> join_type;
	qi::rule<Iterator, std::string()> join_method;
	
	qi::rule<Iterator, std::string()> inv_oper;
	qi::rule<Iterator, std::string()> mul_oper;
	qi::rule<Iterator, std::string()> add_oper;
	qi::rule<Iterator, std::string()> cmp_oper;
	qi::rule<Iterator, std::string()> not_oper;
	qi::rule<Iterator, std::string()> and_oper;
	qi::rule<Iterator, std::string()> xor_oper;
	
	qi::rule<Iterator, std::string()> ident;
	qi::rule<Iterator, StringList()> str_list;
	
	StringList usedNames;
	make_stmt_t make_stmt;
	make_relref_t make_relref;
	make_actref_t make_actref;
	make_referencing_t make_referencing;
};

typedef lex::lexertl::token< char const*, boost::mpl::vector<std::string> > token_type;
typedef lex::lexertl::actor_lexer<token_type> lexer_type;

typedef Lexer<lexer_type>::iterator_type iterator_type;

static const unsigned MAX_OUTPUT = 60;
static void syntaxError( char const* first, char const* last )
{
	if ( last - first > MAX_OUTPUT )
		throw err::Error( err::Error::SYNTAX, "", std::string(first, MAX_OUTPUT) + "..." );
	throw err::Error( err::Error::SYNTAX, "", first );
}

static NodePtr parse( const std::string& ql )
{
	Lexer<lexer_type> l;
	Grammar<iterator_type> g(l);
	
	NodePtr result;
	
	char const* first = ql.c_str();
	char const* last = &first[ql.size()];

	if ( !lex::tokenize_and_parse(first, last, l, g, result) || first != last ) {
		syntaxError( first, last );
	}
	
	return result;
}

std::string compileWithCallback( const std::string& query, CallbackPtr callback )
{
	try {
		if ( callback )
			callback->report_event("start");
		
		NodePtr pt = parse(query);
		
		if ( callback )
			callback->report_event("parse");
		
		if (pt)
			pt = pt->cast<stmt::Query>()->build( callback );
		else
			pt = NodePtr( new err::Error( err::Error::SYNTAX ) );
		
		if ( callback )
			callback->report_event("build");
		
		json::Object json = pt->to_json();
		
		if ( callback )
			callback->report_event("json");
		
		std::string output = json->serialize();
		
		if ( callback )
			callback->report_event("end");
		
		return output;
		
	} catch ( const err::Error& e ) {
		return e.to_json()->serialize();
	}
}

std::string compile( const std::string& query )
{
	return compileWithCallback( query, CallbackPtr() );
}

} // namespace mdbql
