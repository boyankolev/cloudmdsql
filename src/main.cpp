
/*=============================================================================
  Copyright (c) 2016, INRIA, France

  Distributed under the MIT License (See accompanying file LICENSE).
  
  The research leading to this code has been partially funded by the 
  European Commission under FP7 programme project #611068.
=============================================================================*/

#include <fstream>
#include <iostream>
#include <thread>

#include "mdbql.hpp"
#include "callback.hpp"
#include "json.hpp"

using namespace mdbql;

template <typename T>
std::string readQuery( T& f )
{
	std::string ql;
	while ( !f.eof() ) {
		std::string line;
		std::getline( f, line );
		ql += line + "\n";
	}
	return ql;
}

static void run( unsigned tests, const std::string& ql, std::string& output )
{
	if ( tests ) {
		for ( unsigned i = 0 ; i < tests ; ++i ) {
			CallbackPtr callback = ICallback::create();
			compileWithCallback(ql, callback);
			output += callback->to_string() + "\n";
		}
	} else {
		output += compile(ql) + "\n";
	}
}

int main( int argc, char** argv )
{
	std::string ql;
	std::string schema;
	
	unsigned tests = 0;
	unsigned threads = 0;
	unsigned argpos = 1;
	
	if (argc > argpos && std::string(argv[argpos]) == "-test") {
		argpos++;
		if ( argc <= argpos ) {
			tests = 1;
		} else {
			tests = atoi( argv[argpos] );
			argpos++;
		}
	}
	
	if (argc > argpos && std::string(argv[argpos]) == "-threads") {
		argpos++;
		if ( argc <= argpos ) {
			threads = 1;
		} else {
			threads = atoi( argv[argpos] );
			argpos++;
		}
	}
	
	if ( argc <= argpos ) {
		ql = readQuery( std::cin );
		
		std::ifstream f( "schema.json" );
		if ( !f )
			f.open( "/srv/schema.json" );
		if ( f ) {
			schema = readQuery( f );
			f.close();
			
			setCapability( "pdtest", schema );
		}
	} else {
		
		std::ifstream f( argv[argpos] );
		if ( !f )
			return 1;
		ql = readQuery( f );
		f.close();
		
		if ( argc > argpos + 1 ) {
			std::ifstream f( argv[argpos + 1] );
			if ( !f )
				return 1;
			schema = readQuery( f );
			f.close();
			
			setCapability( "pdtest", schema );
		}
	}
	
	if ( tests )
		json::useLibvariant();
	
	if ( threads && tests ) {
		unsigned testsPerThread = tests / threads;
		
		std::vector< std::string > outputs( threads );
		
		typedef std::shared_ptr<std::thread> ThreadPtr;
		std::vector< ThreadPtr > thrs;
		
		for ( unsigned i = 0 ; i < threads ; ++i )
			thrs.push_back( ThreadPtr( new std::thread([testsPerThread, ql, i, &outputs]() { run(testsPerThread, ql, outputs[i]); }) ) );
		for ( unsigned i = 0 ; i < threads ; ++i ) {
			thrs[i]->join();
			std::cout << outputs[i];
		}
	} else {
		std::string output;
		run( tests, ql, output );
		
		std::cout << output;
	}
	
	return 0;
}
