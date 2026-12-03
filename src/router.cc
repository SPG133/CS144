#include "router.hh"

#include <iostream>
#include <limits>

using namespace std;

// route_prefix: The "up-to-32-bit" IPv4 address prefix to match the datagram's destination address against
// prefix_length: For this route to be applicable, how many high-order (most-significant) bits of
//    the route_prefix will need to match the corresponding bits of the datagram's destination address?
// next_hop: The IP address of the next hop. Will be empty if the network is directly attached to the router (in
//    which case, the next hop address should be the datagram's final destination).
// interface_num: The index of the interface to send the datagram out on.
void Router::add_route( const uint32_t route_prefix,
                        const uint8_t prefix_length,
                        const optional<Address> next_hop,
                        const size_t interface_num )
{
  cerr << "DEBUG: adding route " << Address::from_ipv4_numeric( route_prefix ).ip() << "/"
       << static_cast<int>( prefix_length ) << " => " << ( next_hop.has_value() ? next_hop->ip() : "(direct)" )
       << " on interface " << interface_num << "\n";
  route_table_.insert_or_assign( route_prefix,
                                 RouteEntry {
                                   .prefix_length = prefix_length,
                                   .next_hop = next_hop,
                                   .interface_num = interface_num,
                                 } );
  // Your code here.
}

// Go through all the interfaces, and route every incoming datagram to its proper outgoing interface.
void Router::route()
{

  for ( const auto& current_interface : _interfaces ) {

    auto& received_datagrams = current_interface->datagrams_received();
    // cerr << "吉巴= " << current_interface->name() << '\n';
    while ( !received_datagrams.empty() ) {
    
      InternetDatagram datagram = std::move( received_datagrams.front() );

      if ( datagram.header.ttl <= 1 ) {
        received_datagrams.pop();
        continue;
      }

      const RouteEntry* best_route = nullptr;
      int best_prefix_length = -1;

      for ( const auto& [route_prefix, route] : route_table_ ) {
        uint32_t mask = 0;

        if ( route.prefix_length != 0 ) {
          mask = std::numeric_limits<uint32_t>::max() << ( 32 - route.prefix_length );
        }

        const bool matches = ( datagram.header.dst & mask ) == ( route_prefix & mask );

        if ( matches && static_cast<int>( route.prefix_length ) > best_prefix_length ) {
          best_route = &route;
          best_prefix_length = route.prefix_length;
        }
      }
      if ( best_route == nullptr ) {
        received_datagrams.pop();
        continue;
      }

      datagram.header.ttl--;
      datagram.header.compute_checksum();
      Address next_hop = best_route->next_hop.value_or( Address::from_ipv4_numeric( datagram.header.dst ) );

      interface( best_route->interface_num )->send_datagram( datagram, next_hop );
      received_datagrams.pop();
    }
  }
}
