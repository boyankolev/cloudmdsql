
/*=============================================================================
  Copyright (c) 2016, INRIA, France

  Distributed under the MIT License (See accompanying file LICENSE).
  
  The research leading to this code has been partially funded by the 
  European Commission under FP7 programme project #611068.
=============================================================================*/

#ifndef __MDBQL_KEYWORDS_HPP_INCLUDED__
#define __MDBQL_KEYWORDS_HPP_INCLUDED__

#include <string>

namespace mdbql {

enum Keyword
{
	KW_NONE = 256,
	KW_NULL,
	KW_SELECT,
	KW_FROM,
	KW_WHERE,
	KW_JOIN,
	KW_ON,
	KW_INNER,
	KW_OUTER,
	KW_LEFT,
	KW_RIGHT,
	KW_FULL,
	KW_CROSS,
	KW_BIND,
	KW_UNION,
	KW_GROUP,
	KW_HAVING,
	KW_ORDER,
	KW_ASC,
	KW_DESC,
	KW_BY,
	KW_LIMIT,
	KW_DISTINCT,
	KW_ALL,
	KW_INSERT,
	KW_INTO,
	KW_VALUES,
	KW_UPDATE,
	KW_SET,
	KW_DELETE,
	KW_EXECUTE,
	KW_CREATE,
	KW_DROP,
	KW_NOT,
	KW_AND,
	KW_OR,
	KW_XOR,
	KW_BETWEEN,
	KW_IS,
	KW_TRUE,
	KW_FALSE,
	KW_AS,
	KW_IN,
	KW_LIKE,
	KW_CASE,
	KW_WHEN,
	KW_THEN,
	KW_ELSE,
	KW_END,
	KW_CAST,
	KW_REFERENCING,
	KW_WITHPARAMS,
	KW_JOINED,
	KW_NOPUSHDOWN,
	OP_EQ,
	OP_NEQ,
	OP_LT,
	OP_LTE,
	OP_GT,
	OP_GTE,
	OP_PLUS,
	OP_MINUS,
	OP_MULT,
	OP_DIV,
	OP_POW,
	OP_MOD,
	OP_CONCAT
};

Keyword findKeyword(const std::string& kw);

}  // namespace mdbql

#endif // __MDBQL_KEYWORDS_HPP_INCLUDED__
