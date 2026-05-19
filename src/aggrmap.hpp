
/*=============================================================================
  Copyright (c) 2016, INRIA, France

  Distributed under the MIT License (See accompanying file LICENSE).
  
  The research leading to this code has been partially funded by the 
  European Commission under FP7 programme project #611068.
=============================================================================*/

#ifndef __MDBQL_AGGRMAP_HPP_INCLUDED__
#define __MDBQL_AGGRMAP_HPP_INCLUDED__

#include "node.hpp"

namespace mdbql {

struct AggrMap
{
	void addAggregate( NodePtr& holder );
	void addExpression( NodePtr& holder );
	
	bool hasAggregates() const;
	
	void validate( bool extref );
	
	NodePtr aggrOperation;
	
private:
	struct Holder {
		Holder( NodePtr& holder ) : holder( holder ) {}
		NodePtr& holder;
	};
	typedef std::vector< Holder > HolderList;
	
	std::vector< HolderList > aggregates;
	HolderList expressions;
};

}  // namespace mdbql

#endif // __MDBQL_AGGRMAP_HPP_INCLUDED__
