
/*=============================================================================
  Copyright (c) 2016, INRIA, France

  Distributed under the MIT License (See accompanying file LICENSE).
  
  The research leading to this code has been partially funded by the 
  European Commission under FP7 programme project #611068.
=============================================================================*/

#ifndef __MDBQL_JSON_HPP_INCLUDED__
#define __MDBQL_JSON_HPP_INCLUDED__

#include <string>
#include <vector>
#include <memory>

#include "utils.hpp"

namespace json {

	void useLibvariant();
	
	struct IObject : std::enable_shared_from_this<IObject>
	{
		typedef std::shared_ptr< IObject > Ptr;
	
		virtual Ptr add( const std::string& v ) = 0;
		virtual Ptr add( const Ptr& o ) = 0;
		virtual Ptr add( const std::string& k, const std::string& v ) = 0;
		virtual Ptr add( const std::string& k, const Ptr& o ) = 0;
		
		template <typename Cond, typename A>
		Ptr addIf( Cond cond, A a )
		{ if (cond) add(a); return shared_from_this(); }
		
		template <typename Cond, typename A, typename B>
		Ptr addIf( Cond cond, A a, B b )
		{ if (cond) add(a, b); return shared_from_this(); }
		
		virtual Ptr slim() = 0;
		
		virtual std::string serialize( unsigned indent = 0 ) const = 0;
	};
	
	typedef IObject::Ptr Object;
	
	Object Value( const std::string& v );
	Object Array();
	Object JSON();
	
#ifdef USE_LATEST
	Object Schema( const std::string& schema );
	
	bool validate( Object object, Object schema );
#endif
	
	template <typename T> Object ArrayV( const std::vector<T>& values )
	{
		json::Object a = json::Array();
		for ( unsigned i = 0 ; i < values.size() ; ++i )
			a->add( mdbql::to_string(values[i]) );
		return a;
	}
	
	template <typename T> Object ArrayO( const std::vector<T>& values )
	{
		json::Object a = json::Array();
		for ( unsigned i = 0 ; i < values.size() ; ++i )
			if ( values[i] )
				a->add( values[i]->to_json() );
		return a;
	}

}  // namespace json

#endif // __MDBQL_JSON_HPP_INCLUDED__
