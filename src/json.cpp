
/*=============================================================================
  Copyright (c) 2016, INRIA, France

  Distributed under the MIT License (See accompanying file LICENSE).
  
  The research leading to this code has been partially funded by the 
  European Commission under FP7 programme project #611068.
=============================================================================*/

#ifdef USE_LATEST
#include <Variant/Schema.h>
#include <mutex>
#endif

#include "json.hpp"
#include "utils.hpp"

#define INDENT_RATE 2
#define INDENT_SYMBOL ' '

static const char escapeSymbol = '\\';
static const std::string escapeWhat = "\\\n\r\t\"/";
static const std::string escapeHow = "\\nrt\"/";

static std::string escape( const std::string& str )
{
	return mdbql::escape( str, escapeSymbol, escapeWhat, escapeHow );
}

namespace json {
	
	static bool useVariant = false;
	
	void useLibvariant()
	{ useVariant = true; }

	struct ValueImpl : IObject
	{
		ValueImpl( const std::string& v ) : value( v ) {}
		
		virtual Ptr add( const std::string& v ) { return Ptr(); }
		virtual Ptr add( const Ptr& o ) { return Ptr(); }
		virtual Ptr add( const std::string& k, const std::string& v ) { return Ptr(); }
		virtual Ptr add( const std::string& k, const Ptr& o ) { return Ptr(); }
		
		virtual Ptr slim() { return Ptr(); }
		
		virtual std::string serialize( unsigned indent ) const
		{
			return '\"' + ::escape(value) + '\"';
		}
		
		std::string value;
	};

	struct ArrayImpl : IObject
	{
		ArrayImpl() {}
		ArrayImpl( unsigned r )
		{ array.reserve( r ); }
		
		virtual Ptr add( const std::string& v )
		{ array.push_back( IObject::Ptr( new ValueImpl(v) ) ); return shared_from_this(); }
		
		virtual Ptr add( const Ptr& o )
		{ array.push_back( o ); return shared_from_this(); }
		
		virtual Ptr add( const std::string& k, const std::string& v ) { return Ptr(); }
		virtual Ptr add( const std::string& k, const Ptr& o ) { return Ptr(); }
		
		virtual Ptr slim() { singleline = true; return shared_from_this(); }
		
		virtual std::string serialize( unsigned indent ) const
		{
			std::string result = "[";
			
			if ( !singleline ) {
				for ( unsigned i = 0 ; i < array.size() ; ++i ) {
					result += '\n' + std::string( (indent + 1)*INDENT_RATE, INDENT_SYMBOL ) + array[i]->serialize( indent + 1 );
					if ( i < array.size() - 1 )
						result += ',';
				}
				result += '\n' + std::string( indent*INDENT_RATE, INDENT_SYMBOL );
			} else {
				for ( unsigned i = 0 ; i < array.size() ; ++i )
					result += ' ' + array[i]->serialize( 0 ) + ( i < array.size() - 1 ? ',' : ' ' );
			}
			result += "]";
			
			return result;
		}
		
		std::vector< Ptr > array;
		bool singleline = false;
	};
	
	struct KV
	{
		KV() {}
		KV( const std::string& k, const std::string& v ) : key( k ), value( Value(v) ) {}
		KV( const std::string& k, const Object& o) : key( k ), value( o ) {}
		
		std::string key;
		Object value;
	};
	
	struct JsonImpl : IObject
	{
		JsonImpl() {}
		JsonImpl( unsigned r )
		{ dict.reserve( r ); }
		
		virtual Ptr add( const std::string& v ) { return Ptr(); }
		virtual Ptr add( const Ptr& o ) { return Ptr(); }
		
		virtual Ptr add( const std::string& k, const std::string& v )
		{ dict.push_back( KV( k, v ) ); return shared_from_this(); }
		
		virtual Ptr add( const std::string& k, const Ptr& o )
		{ dict.push_back( KV( k, o ) ); return shared_from_this(); }
		
		virtual Ptr slim() { singleline = true; return shared_from_this(); }
		
		virtual std::string serialize( unsigned indent ) const
		{
			std::string result = "{";
			
			if ( !singleline ) {
				for ( unsigned i = 0 ; i < dict.size() ; ++i ) {
					result += '\n' + std::string( (indent + 1)*INDENT_RATE, INDENT_SYMBOL ) + '\"' + dict[i].key + "\": " + dict[i].value->serialize( indent + 1 );
					if ( i < dict.size() - 1 )
						result += ',';
				}
				result += '\n' + std::string( indent*INDENT_RATE, INDENT_SYMBOL );
			} else {
				for ( unsigned i = 0 ; i < dict.size() ; ++i )
					result += " \"" + dict[i].key + "\": " + dict[i].value->serialize( 0 ) + ( i < dict.size() - 1 ? ',' : ' ' );
			}
			result += "}";
			
			return result;
		}
		
		std::vector< KV > dict;
		bool singleline = false;
	};
	
#ifdef USE_LATEST
	struct VariantImpl : IObject
	{
		VariantImpl() {}
		VariantImpl( const std::string& v ) : object( v ) {}
		
		virtual Ptr add( const std::string& v )
		{
			object.Append(v);
			return shared_from_this();
		}
		
		virtual Ptr add( const Ptr& o )
		{
			VariantImpl& that = (VariantImpl&)*o;
			object.Append(that.object);
			return shared_from_this();
		}
		
		virtual Ptr add( const std::string& k, const std::string& v )
		{
			object[k] = v;
			return shared_from_this();
		}
		
		virtual Ptr add( const std::string& k, const Ptr& o )
		{
			VariantImpl& that = (VariantImpl&)*o;
			object[k] = that.object;
			return shared_from_this();
		}
		
		virtual Ptr slim() { return shared_from_this(); }
		
		virtual std::string serialize( unsigned indent ) const
		{ return libvariant::SerializeJSON( object ); }
		
		libvariant::Variant object;
	};
	
	struct SchemaImpl : IObject
	{
		SchemaImpl() {}
		SchemaImpl( const std::string& strSchema )
		{
			this->schema = libvariant::DeserializeJSON( strSchema.c_str() );
			libvariant::SchemaLoader::NormSchema( this->schema, "" );
		}
		
		virtual Ptr add( const std::string& v ) { return Ptr(); }
		virtual Ptr add( const Ptr& o ) { return Ptr(); }
		virtual Ptr add( const std::string& k, const std::string& v ) { return Ptr(); }
		virtual Ptr add( const std::string& k, const Ptr& o ) { return Ptr(); }
		
		virtual Ptr slim() { return Ptr(); }
		
		virtual std::string serialize( unsigned indent ) const
		{ return libvariant::SerializeJSON( schema ); }
		
		std::mutex schemaMutex;
		libvariant::Variant schema;
	};
#endif
	
	Object Value( const std::string& v )
	{
#ifdef USE_LATEST
		if ( useVariant )
			return IObject::Ptr( new VariantImpl( v ) );
#endif
		return IObject::Ptr( new ValueImpl( v ) );
	}
	
	Object Array()
	{
#ifdef USE_LATEST
		if ( useVariant )
			return IObject::Ptr( new VariantImpl );
#endif
		return IObject::Ptr( new ArrayImpl );
	}
	
	Object JSON()
	{
#ifdef USE_LATEST
		if ( useVariant )
			return IObject::Ptr( new VariantImpl );
#endif
		return IObject::Ptr( new JsonImpl );
	}
	
#ifdef USE_LATEST
	Object Schema( const std::string& schema )
	{
		try {
			return IObject::Ptr( new SchemaImpl(schema) );
		} catch (...) {
			return Object();
		}
	}
	
	bool validate( Object object, Object schema )
	{
		try {
			libvariant::Variant j;
			if ( useVariant )
				j["plan"] = ((VariantImpl&)*object).object;
			else
				j = libvariant::DeserializeJSON( JSON()->add("plan", object)->serialize() );
			
			SchemaImpl& s = (SchemaImpl&)(*schema);
			s.schemaMutex.lock();
			libvariant::SchemaResult r = libvariant::SchemaValidate( s.schema, j );
			s.schemaMutex.unlock();
			return !r.Error();
		} catch(...) {
			return false;
		}
	}
#endif

} // namespace json
