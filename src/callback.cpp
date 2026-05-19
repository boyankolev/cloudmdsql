
/*=============================================================================
  Copyright (c) 2016, INRIA, France

  Distributed under the MIT License (See accompanying file LICENSE).
  
  The research leading to this code has been partially funded by the 
  European Commission under FP7 programme project #611068.
=============================================================================*/

#include <ctime>
#include <list>

#include "utils.hpp"
#include "callback.hpp"

namespace mdbql {

struct Callback : ICallback
{
	Callback()
	{
		inittime = clock();
	}
	
	virtual void report_event( const std::string& tag )
	{
		Event e = { tag, (unsigned) ( (float)(clock() - inittime) / (CLOCKS_PER_SEC/1000) ) };
		events.push_back( e );
	}
	
	virtual std::string to_string() const
	{
		std::string retval;
		
		std::string tags[] = { "parse", "analyze", "optimize", "build" };
		unsigned currtag = 0;
		unsigned currtime = 0;
		
		for ( auto it = events.begin() ; it != events.end() ; ++it ) {
			if ( it->tag == tags[currtag] ) {
				if ( currtag > 0 ) retval += ",";
				retval += mdbql::to_string(it->msec - currtime);
				currtime = it->msec;
				currtag++;
			}
		}
		return retval;
	}
	
	struct Event
	{
		std::string tag;
		unsigned msec;
	};
	
	typedef std::list< Event > EventList;
	
	EventList events;
	clock_t inittime;
};

CallbackPtr ICallback::create()
{
	return CallbackPtr( new Callback );
}

}  // namespace mdbql
