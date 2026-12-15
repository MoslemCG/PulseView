#include "TelemetryMath.h"
#include "InternetTraffic.h"
#include <iostream>
#include <limits>
#include <stdexcept>
void require(bool condition,const char* message){if(!condition)throw std::runtime_error(message);}
int main(){
 try {
  using namespace pulse;
  require(Rate(100,500,2).value()==200,"actual elapsed time");
  require(!Rate(500,100,2),"counter reset must not wrap into a huge rate");
  require(!Rate(0,1,0),"zero interval");
  require(!Rate(0,1,std::numeric_limits<double>::quiet_NaN()),"NaN interval");
  require(CpuBusy(0,0,0,25,50,50).value()==75,"kernel time includes idle");
  require(!CpuBusy(0,0,0,0,0,0),"initial CPU baseline");
  require(Percent(12,24)==50,"memory percent");
  require(Percent(30,24)==100,"clamp utilization");
  require(BusiestEngine({{"3d",75},{"compute",90},{"copy",15}})==90,"use busiest physical engine, not sum or average");
  require(BusiestEngine({{"engine",130}})==100,"clamp aggregate process contributions");
  require(StableHash("adapter-A")==StableHash("adapter-A"),"stable device key");
  require(StableHash("adapter-A")!=StableHash("adapter-B"),"distinct device key");
  const std::array<LocalPrefix,4> local{{{{8,8,4,10},4,24,true},{{0x20,1,0x48,0x60,1},16,64,true},
                                         {{192,168,10,5},4,24,true},{{10,8,0,1},4,1,false}}};
  using IPv4=std::array<std::uint8_t,4>;
  using IPv6=std::array<std::uint8_t,16>;
  for(auto ip:{IPv4{10},IPv4{127},IPv4{169,254},IPv4{172,16},IPv4{172,31},IPv4{192,168},
               IPv4{100,64},IPv4{100,127},IPv4{224},IPv4{255},IPv4{8,8,4,20}})
    require(!PublicPeer(ip,local),"LAN, CGNAT, local prefix or multicast accepted");
  for(auto ip:{IPv6{},IPv6{0xfc},IPv6{0xfd},IPv6{0xfe,0x80},IPv6{0xff},IPv6{0x20,1,0x48,0x60,1},
               IPv6{0,0,0,0,0,0,0,0,0,0,255,255,192,168,0,3}})
    require(!PublicPeer(ip,local),"non-public IPv6 accepted");
  require(PublicPeer(IPv4{8,8,8,8},local) && PublicPeer(IPv6{0x26,6,0x47},local),"public address rejected");
  for(const unsigned id:{10,11,26,27,42,43,58,59}){
    const bool incoming=id%2, v6=id==26||id==27||id==58||id==59;
    std::array<std::uint8_t,40> event{};
    event[4]=1;event[5]=2;
    const auto peer=incoming?(v6?24:12):8;
    const unsigned width=v6?16:4;
    const unsigned opposite=peer==8?8+width:8;
    const auto& own=local[v6?1:0].address;
    std::copy_n(own.begin(),width,event.begin()+opposite);
    TrafficBytes sum;
    event[peer]=v6?0xfd:10;
    require(CountInternetEvent(id,0,event,local,sum)&&!sum.sent&&!sum.received,"private event counted");
    event[peer]=v6?0x26:8;
    require(CountInternetEvent(id,0,event,local,sum),"valid event rejected");
    require(sum.received==(incoming?513:0)&&sum.sent==(incoming?0:513),"wrong direction or size");
    require(!CountInternetEvent(id,0,{},local,sum)&&!CountInternetEvent(id,1,event,local,sum),"unknown layout accepted");
    require(CountInternetEvent(12,0,event,local,sum)&&sum.received+sum.sent==513,"connection event counted");
    std::copy_n(own.begin(),width,event.begin()+peer);
    std::fill_n(event.begin()+opposite,width,0);
    event[opposite]=v6?0x26:8;
    require(CountInternetEvent(id,0,event,local,sum),"reversed layout rejected");
    require(sum.received==(incoming?1026:0)&&sum.sent==(incoming?0:1026),"public peer missed in other field");
    event[opposite]=v6?0xfd:10;
    require(CountInternetEvent(id,0,event,local,sum)&&sum.received+sum.sent==1026,"public local interface counted");
  }
  for (const unsigned direction:{0,1}) {
    TrafficBytes sum;
    auto packet=[&](unsigned id,auto a,auto b,unsigned bytes){
      std::array<std::uint8_t,40> event{};
      event[4]=static_cast<std::uint8_t>(bytes);
      std::copy(a.begin(),a.end(),event.begin()+8);
      std::copy(b.begin(),b.end(),event.begin()+8+a.size());
      require(CountInternetEvent(id+direction,0,event,local,sum),"transport event rejected");
    };
    const IPv4 real{192,168,10,5},tun{10,8,0,1},web{1,1,1,1},relay{9,9,9,9},loop{127,0,0,1};
    packet(10,loop,loop,100);
    packet(10,real,IPv4{192,168,10,19},200);
    require(!sum.MissingTransport()&&!sum.sent&&!sum.received,"loopback proxy or LAN transfer counted");
    packet(10,tun,web,100);
    require(sum.MissingTransport()&&!sum.sent&&!sum.received,"virtual-only connection reported");
    TrafficBytes window;
    window.Add(sum);
    sum={};
    packet(42,relay,real,120);
    window.Add(sum);
    require(!window.MissingTransport()&&window.sent+window.received==120,"VPN transport counted twice");
    InternetUsage usage;
    require(!usage.measured && usage.Record(window) && usage.measured, "first filtered interval missing");
    require(!usage.Record({0,0,true,false}), "unavailable interval counted");
    require(usage.Record({}) && usage.Record({23,42}), "idle or valid interval rejected");
    require(usage.received==(direction?143:23) && usage.sent==(direction?42:162), "wrong cumulative filtered totals");
    packet(10,web,real,40);
    packet(10,real,relay,35);
    require((direction?sum.received:sum.sent)==195,"split tunnel or outgoing proxy path lost");
    packet(26,IPv6{0,0,0,0,0,0,0,0,0,0,255,255,192,168,10,5},
              IPv6{0,0,0,0,0,0,0,0,0,0,255,255,1,1,1,1},10);
    require(sum.received+sum.sent==205,"IPv4-mapped transport missed");
  }
  std::cout<<"Portable telemetry checks passed\n";return 0;
 }catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}
}
