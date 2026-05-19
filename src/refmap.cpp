
/*=============================================================================
  Copyright (c) 2016, INRIA, France

  Distributed under the MIT License (See accompanying file LICENSE).
  
  The research leading to this code has been partially funded by the 
  European Commission under FP7 programme project #611068.
=============================================================================*/

#include "refmap.hpp"
#include "expression.hpp"
#include "error.hpp"

namespace mdbql {

DataType RefMap::initialize( const IContext& ctx, const StringList& relrefs, NodePtr attributeRef, bool allowExtref )
{
	expr::AttributeRef * a = attributeRef->cast<expr::AttributeRef>();
	
	if ( allowExtref ) {
		// workaround to easily discard the initial idea of mixing local and external references
		a->extref = true;
		this->extref = true;
		return TYPE_UNKNOWN;
	}
	
	IContext::ColDef col;
	
	if ( a->colref[0] == "*" )
		throw err::Error( err::Error::SEMANTIC, "invalid use of *", a->to_sql() );
	
	if ( a->colref.size() == 1 ) {
		
		if ( !ctx.findColumn( col, relrefs, a->colref[0] ) )
			extref = true;
		
	} else if ( a->colref.size() == 2 ) {
		
		unsigned tblpos;
		if ( !in_list(a->colref[1], relrefs) || !ctx.findAlias( tblpos, a->colref[1] ) )
			extref = true;
		else if ( !ctx.findColumn( col, tblpos, a->colref[0] ) )
			throw err::Error( err::Error::SEMANTIC, "column does not exist", a->to_sql() );
		else
			col.relref = a->colref[1];
		
	} else {
		extref = true;
	}
	
	if ( !allowExtref && extref ) {
		throw err::Error( err::Error::SEMANTIC, "column does not exist", a->to_sql() );
	}
	
	if ( !extref ) {
		
		if ( a->colref.size() == 1 )
			a->colref.push_back(col.relref);
		a->columnIndex = col.colpos;
		a->columnCount = ctx.getTableSize( col.tblpos );
		
		ColMap colmap( a->columnCount );
		AttRef attRef;
		attRef.node = attributeRef;
		colmap[col.colpos].push_back( attRef );
		relmap[col.relref] = colmap;
		
		return a->datatype = col.datatype;
	} else {
		return a->datatype = TYPE_UNKNOWN;
	}
}

void RefMap::addAttributeRef( NodePtr attributeRef )
{
	expr::AttributeRef * a = attributeRef->cast<expr::AttributeRef>();
	if ( a->extref ) {
		this->extref = true;
		return;
	}
	
	if ( a->colref.size() == 2 && a->columnIndex >= 0 ) { // should be always true
		std::string relname = a->colref[1];
		std::string colname = a->colref[0];
		int colpos = a->columnIndex;
		
		ColMap& colmap = relmap[relname];
		if ( colmap.size() == 0 )
			colmap.resize( a->columnCount );
		
		AttRef attRef;
		attRef.node = attributeRef;
		colmap[colpos].push_back( attRef );
	}
}

bool RefMap::parameterized() const
{
	return !parammap.empty();
}

void RefMap::addParam( NodePtr param )
{
	expr::Param * p = param->cast<expr::Param>();
	this->parammap[ p->name ].push_back( param );
}

bool RefMap::merge( const RefMap& rhs, bool transient )
{
	bool modified = false;
	
	for ( RelMap::const_iterator it = rhs.relmap.begin() ; it != rhs.relmap.end() ; ++it ) {
		
		ColMap& thisColMap = this->relmap[it->first];
		const ColMap& thatColMap = it->second;
		
		if ( thisColMap.size() == 0 )
			thisColMap.resize( thatColMap.size() );
		
		for ( unsigned i = 0 ; i < thisColMap.size() ; ++i ) {
			if ( thisColMap[i].size() == 0 && thatColMap[i].size() > 0 ) {
				modified = true;
			}
			
			for ( AttRefList::const_iterator it = thatColMap[i].begin() ; it != thatColMap[i].end() ; ++it ) {
				AttRef attRef = *it;
				attRef.transient = transient;
				thisColMap[i].push_back( attRef );
			}
		}
	}
	
	if ( rhs.extref && !this->extref ) {
		modified = true;
		this->extref = true;
	}
	
	for ( auto it = rhs.parammap.begin() ; it != rhs.parammap.end() ; ++it ) {
		std::list< NodePtr >& paramList = this->parammap[ it->first ];
		paramList.insert( paramList.end(), it->second.begin(), it->second.end() );
	}
	
	return modified;
}

RefMap RefMap::filter( const StringList& relrefs ) const
{
	RefMap result;
	
	for ( StringList::const_iterator rrit = relrefs.begin() ; rrit != relrefs.end() ; ++rrit ) {
		RelMap::const_iterator rmit = this->relmap.find( *rrit );
		if ( rmit != this->relmap.end() ) {
			result.relmap[ *rrit ] = rmit->second;
		}
	}
	
	return result;
}

bool RefMap::isSubsetOf( const StringList& relrefs ) const
{
	if ( this->extref )
		return false;
	
	for ( RelMap::const_iterator it = this->relmap.begin() ; it != this->relmap.end() ; ++it )
		if ( !in_list( it->first, relrefs ) )
			return false;
	return true;
}

void RefMap::project( NodeList& columns, int operandIndex, bool atLeaf )
{
	struct ProjectionColumnData { DataType coltype; unsigned colpos; AttRefList * attreflist; } ;
	std::vector<ProjectionColumnData> projectionData;
	
	unsigned curr = 0;
	for ( RelMap::iterator itr = relmap.begin() ; itr != relmap.end() ; ++itr ) {
		
		ColMap& colmap = itr->second;
		for ( unsigned colpos = 0 ; colpos < colmap.size() ; ++colpos ) {
			
			AttRefList& attreflist = colmap[colpos];
			bool colActive = false;
			DataType coltype = TYPE_UNKNOWN;
			
			for ( AttRefList::iterator ita = attreflist.begin() ; ita != attreflist.end() ; ) {
				if ( !ita->transient ) {
					expr::AttributeRef * a = ita->node->cast<expr::AttributeRef>();
					a->columnIndex = curr;
					a->operandIndex = ita->useOperandIndex ? operandIndex : -1;
					ita = attreflist.erase( ita );
					colActive = true;
					coltype = a->datatype;
				} else {
					ita->transient = false;
					ita->useOperandIndex = true; // assuming that transient refs come only from join conditions
					++ita;
				}
			}
			
			if ( colActive ) {
				ProjectionColumnData pcd = { coltype, colpos, &attreflist };
				projectionData.push_back( pcd );
				++curr;
			}
		}
	}
	
	columns.resize( projectionData.size() );
	for ( unsigned i = 0 ; i < projectionData.size() ; ++i ) {
		ProjectionColumnData& pcd = projectionData[i];
		
		expr::AttributeRef * a = new expr::AttributeRef;
		a->datatype = pcd.coltype;
		columns[i] = NodePtr(a);
		
		if ( atLeaf ) {
			a->columnIndex = pcd.colpos;
			a->operandIndex = -1;
		} else {
			AttRef attRef;
			attRef.node = columns[i];
			attRef.useOperandIndex = true; // assuming that non-at-leaf projections can only be join results
			pcd.attreflist->push_back( attRef );
		}
	}
}

bool RefMap::substitute( const NodeList& what, const NodeList& with )
{
	NodeList newAttRefs;
	
	for ( RelMap::iterator itr = relmap.begin() ; itr != relmap.end() ; ++itr ) {
		
		ColMap& colmap = itr->second;
		for ( unsigned colpos = 0 ; colpos < colmap.size() ; ++colpos ) {
			
			AttRefList& attreflist = colmap[colpos];
			for ( AttRefList::iterator ita = attreflist.begin() ; ita != attreflist.end() ; ++ita ) {
				
				expr::AttributeRef * a = ita->node->cast<expr::AttributeRef>();
				
				unsigned i = 0;
				for ( ; i < what.size() ; ++i ) {
					const expr::AttributeRef * what_a = what[i]->cast<expr::AttributeRef>();
					if ( a->colref[0] == what_a->colref[0] && a->colref[1] == what_a->colref[1] )
						break;
				}
				
				if ( i >= what.size() )
					return false;
				
				const expr::AttributeRef * with_a = with[i]->cast<expr::AttributeRef>();
				*a = *with_a;
				newAttRefs.push_back(ita->node);
			}
		}
	}
	
	relmap.clear();
	
	for ( unsigned i = 0 ; i < newAttRefs.size() ; ++i )
		addAttributeRef( newAttRefs[i] );
	return true;
}

void RefMap::substituteParams( StringList& parentNames, std::vector< ParamDef >& paramDefs, const std::function< std::string( const std::string& ) >& genName )
{
	for ( auto itm = parammap.begin() ; itm != parammap.end() ; ++itm ) {
		parentNames.push_back( itm->first );
		
		ParamDef paramDef;
		paramDef.name = genName( itm->first );
		paramDef.datatype = TYPE_UNKNOWN;
		
		for ( auto itp = itm->second.begin() ; itp != itm->second.end() ; ++itp ) {
			expr::Param * p = (*itp)->cast<expr::Param>();
			p->name = paramDef.name;
			if ( paramDef.datatype == TYPE_UNKNOWN )
				paramDef.datatype = p->datatype;
		}
		
		paramDefs.push_back( paramDef );
	}
}

StringList RefMap::extractRelrefs() const
{
	StringList relrefs;
	
	for ( RelMap::const_iterator itr = relmap.begin() ; itr != relmap.end() ; ++itr )
		relrefs.push_back( itr->first );
	
	return relrefs;
}

}
