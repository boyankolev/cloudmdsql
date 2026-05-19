
/*=============================================================================
  Copyright (c) 2016, INRIA, France

  Distributed under the MIT License (See accompanying file LICENSE).
  
  The research leading to this code has been partially funded by the 
  European Commission under FP7 programme project #611068.
=============================================================================*/

#include <string>
#include <map>

#include "keywords.hpp"
#include "utils.hpp"

#define KWADD(kw) << KW(#kw, KW_##kw)

namespace mdbql {

struct KW
{
	KW( const std::string& kw, Keyword id ) : kw(kw), id(id) {}
	
	std::string kw;
	Keyword id;
};

class KeywordsMap : public std::map<std::string, Keyword>
{
public:
	KeywordsMap& operator<<( const KW& kw )
	{
		(*this)[kw.kw] = kw.id;
		return *this;
	}
};

static const KeywordsMap keywords = KeywordsMap()
	KWADD(NULL)
	KWADD(SELECT)
	KWADD(FROM)
	KWADD(WHERE)
	KWADD(JOIN)
	KWADD(ON)
	KWADD(INNER)
	KWADD(OUTER)
	KWADD(LEFT)
	KWADD(RIGHT)
	KWADD(FULL)
	KWADD(CROSS)
	KWADD(BIND)
	KWADD(UNION)
	KWADD(GROUP)
	KWADD(HAVING)
	KWADD(ORDER)
	KWADD(ASC)
	KWADD(DESC)
	KWADD(BY)
	KWADD(LIMIT)
	KWADD(DISTINCT)
	KWADD(ALL)
	KWADD(INSERT)
	KWADD(INTO)
	KWADD(VALUES)
	KWADD(UPDATE)
	KWADD(SET)
	KWADD(DELETE)
	KWADD(EXECUTE)
	KWADD(CREATE)
	KWADD(DROP)
	KWADD(NOT)
	KWADD(AND)
	KWADD(OR)
	KWADD(XOR)
	KWADD(BETWEEN)
	KWADD(IS)
	KWADD(TRUE)
	KWADD(FALSE)
	KWADD(AS)
	KWADD(IN)
	KWADD(LIKE)
	KWADD(CASE)
	KWADD(WHEN)
	KWADD(THEN)
	KWADD(ELSE)
	KWADD(END)
	KWADD(CAST)
	KWADD(REFERENCING)
	KWADD(WITHPARAMS)
	KWADD(JOINED)
	KWADD(NOPUSHDOWN)
	<< KW("=",  OP_EQ)
	<< KW("<>", OP_NEQ)
	<< KW("<",  OP_LT)
	<< KW("<=", OP_LTE)
	<< KW(">",  OP_GT)
	<< KW(">=", OP_GTE)
	<< KW("+",  OP_PLUS)
	<< KW("-",  OP_MINUS)
	<< KW("*",  OP_MULT)
	<< KW("/",  OP_DIV)
	<< KW("^",  OP_POW)
	<< KW("%",  OP_MOD)
	<< KW("||", OP_CONCAT)
;

Keyword findKeyword( const std::string& kw )
{
	KeywordsMap::const_iterator it = keywords.find( upcase(kw) );
	if ( it != keywords.end() )
		return it->second;
	return KW_NONE;
}

}  // namespace mdbql
