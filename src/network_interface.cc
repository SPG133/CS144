#include <iostream>

#include "arp_message.hh"
#include "exception.hh"
#include "network_interface.hh"

using namespace std;

//! \param[in] ethernet_address Ethernet (what ARP calls "hardware") address of the interface
//! \param[in] ip_address IP (what ARP calls "protocol") address of the interface
NetworkInterface::NetworkInterface( string_view name,
                                    shared_ptr<OutputPort> port,
                                    const EthernetAddress& ethernet_address,
                                    const Address& ip_address )
  : name_( name )
  , port_( notnull( "OutputPort", move( port ) ) )
  , ethernet_address_( ethernet_address )
  , ip_address_( ip_address )
{
  cerr << "DEBUG: Network interface has Ethernet address " << to_string( ethernet_address ) << " and IP address "
       << ip_address.ip() << "\n";
}

//! \param[in] dgram the IPv4 datagram to be sent
//! \param[in] next_hop the IP address of the interface to send it to (typically a router or default gateway, but
//! may also be another host if directly connected to the same network as the destination) Note: the Address type
//! can be converted to a uint32_t (raw 32-bit IP address) by using the Address::ipv4_numeric() method.
void NetworkInterface::send_datagram( const InternetDatagram& dgram, const Address& next_hop )
{
  if ( arp_table_.contains( next_hop.ipv4_numeric() ) ) {
    EthernetFrame newFrame;
    newFrame.payload = serialize( dgram );
    newFrame.header.type = EthernetHeader::TYPE_IPv4;
    newFrame.header.src = ethernet_address_;
    newFrame.header.dst = arp_table_[next_hop.ipv4_numeric()].ethernet_address;
    transmit( newFrame );
  } else {
    ARPMessage arp_request;

    arp_request.opcode = ARPMessage::OPCODE_REQUEST;
    arp_request.sender_ethernet_address = ethernet_address_;
    arp_request.sender_ip_address = ip_address_.ipv4_numeric();
    // arp_request.target_ethernet_address = EthernetAddress {};
    arp_request.target_ip_address = next_hop.ipv4_numeric();

    EthernetFrame frame;

    frame.header.dst = ETHERNET_BROADCAST;
    frame.header.src = ethernet_address_;
    frame.header.type = EthernetHeader::TYPE_ARP;
    frame.payload = serialize( arp_request );
    const auto it = arp_request_times_.find( next_hop.ipv4_numeric() );

    if ( it == arp_request_times_.end() ) {
      transmit( frame );
      const uint32_t ip = next_hop.ipv4_numeric();

      arp_request_times_[ip] = elapsed_ms_;
      // 从来没有向这个 IP 发送过 ARP Request
    } else {
      const uint64_t elapsed_since_request = elapsed_ms_ - it->second;

      if ( elapsed_since_request >= 5000 ) {
        transmit( frame );
        const uint32_t ip = next_hop.ipv4_numeric();

        arp_request_times_[ip] = elapsed_ms_;
        // 已经达到或超过 5 秒
      } else {
        // 还没有达到 5 秒
      }
    }

    if ( arp_table_.contains( next_hop.ipv4_numeric() ) ) {
      send_datagram( dgram, next_hop );
    } else {
      pending_datagrams_[next_hop.ipv4_numeric()].push( dgram );
    }
  }
  //(void)dgram;
  //(void)next_hop;
}

//! \param[in] frame the incoming Ethernet frame
void NetworkInterface::recv_frame( const EthernetFrame& frame )
{
  // Your code here.
  if ( frame.header.type == EthernetHeader::TYPE_IPv4 ) {
    InternetDatagram datagram;

    if ( frame.header.dst == ethernet_address_ && parse( datagram, frame.payload ) ) {
      datagrams_received_.push( std::move( datagram ) );
    }
  } else {
    if ( frame.header.type == EthernetHeader::TYPE_ARP ) {
      ARPMessage arp_message;
      parse( arp_message, frame.payload );
      if ( arp_message.opcode == ARPMessage::OPCODE_REQUEST
           && arp_message.target_ip_address == ip_address_.ipv4_numeric() ) {
        ARPMessage arp_reply;

        arp_reply.opcode = ARPMessage::OPCODE_REPLY;
        arp_reply.sender_ethernet_address = ethernet_address_;
        arp_reply.sender_ip_address = ip_address_.ipv4_numeric();
        arp_reply.target_ethernet_address = arp_message.sender_ethernet_address;
        arp_reply.target_ip_address = arp_message.sender_ip_address;

        EthernetFrame newFrame;

        arp_table_[arp_reply.target_ip_address] = ArpEntry { arp_message.sender_ethernet_address, elapsed_ms_ };

        newFrame.header.dst = arp_message.sender_ethernet_address;
        newFrame.header.src = ethernet_address_;
        newFrame.header.type = EthernetHeader::TYPE_ARP;
        newFrame.payload = serialize( arp_reply );

        transmit( newFrame );
      } else if ( arp_message.opcode == ARPMessage::OPCODE_REPLY ) {
        arp_table_[arp_message.sender_ip_address] = ArpEntry { arp_message.sender_ethernet_address, elapsed_ms_ };
        const auto it = pending_datagrams_.find( arp_message.sender_ip_address );

        if ( it != pending_datagrams_.end() ) {
          auto& pending_queue = it->second;

          const Address next_hop = Address::from_ipv4_numeric( it->first );

          while ( !pending_queue.empty() ) {
            send_datagram( pending_queue.front(), next_hop );
            pending_queue.pop();
          }

          // pending_datagrams_.erase( it );
        }
      }
    }
  }
}

//! \param[in] ms_since_last_tick the number of milliseconds since the last call to this method
void NetworkInterface::tick( const size_t ms_since_last_tick )
{
  // Your code here.
  elapsed_ms_ += ms_since_last_tick;
  // elapsed_ms_ += ms_since_last_tick;

  // 删除超过 30 秒的 IP → MAC 映射
  for ( auto it = arp_table_.begin(); it != arp_table_.end(); ) {
    const uint64_t age = elapsed_ms_ - it->second.created_at_ms;

    if ( age >= 30000 ) {
      it = arp_table_.erase( it );
    } else {
      ++it;
    }
  }

  // 删除超过 5 秒的 ARP 请求时间记录
  /* for ( auto it = arp_request_times_.begin(); it != arp_request_times_.end(); ) {
     const uint64_t age = elapsed_ms_ - it->second;

     if ( age >= 5000 ) {
       it = arp_request_times_.erase( it );
     } else {
       ++it;
     }
   }*/
}
