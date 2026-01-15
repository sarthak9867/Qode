
#include <time.h>
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/tcp.h>
#include <sys/epoll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <atomic>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include <algorithm>

#include "../common/protocol.h"
#include "../common/parser.h"
#include "../common/cache.h"
#include "../common/latency_tracker.h"
#include "../common/time.h"

static int set_nonblocking(int fd) {
  int flags = fcntl(fd, F_GETFL, 0);
  if (flags == -1) return -1;
  return fcntl(fd, F_SETFL, flags | O_NONBLOCK);
}
static bool set_tcp_nodelay(int fd) {
  int on=1;
  return setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &on, sizeof(on)) == 0;
}
static bool set_rcvbuf(int fd, int bytes) {
  return setsockopt(fd, SOL_SOCKET, SO_RCVBUF, &bytes, sizeof(bytes)) == 0;
}

static void term_clear(){ std::printf("\033[2J\033[H"); }

static void usage(const char* a0){
  std::fprintf(stderr,"Usage: %s --host 127.0.0.1 --port 9876 --symbols 500\n",a0);
}

int main(int argc,char** argv){
  std::string host="127.0.0.1";
  uint16_t port=9876;
  uint16_t symbols=500;
  for(int i=1;i<argc;++i){
    std::string a=argv[i];
    if(a=="--host"&&i+1<argc) host=argv[++i];
    else if(a=="--port"&&i+1<argc) port=(uint16_t)std::stoi(argv[++i]);
    else if(a=="--symbols"&&i+1<argc) symbols=(uint16_t)std::stoi(argv[++i]);
    else { usage(argv[0]); return 1; }
  }

  mdp::SymbolCache cache(symbols);
  mdp::LatencyTracker lat;

  auto connect_socket = [&]()->int{
    int fd=socket(AF_INET,SOCK_STREAM,0);
    if(fd<0) return -1;
    set_nonblocking(fd);
    set_tcp_nodelay(fd);
    set_rcvbuf(fd, 4<<20);
    sockaddr_in addr{}; addr.sin_family=AF_INET; addr.sin_port=htons(port);
    if(inet_pton(AF_INET, host.c_str(), &addr.sin_addr)!=1){ close(fd); return -1; }
    int rc=connect(fd,(sockaddr*)&addr,sizeof(addr));
    if(rc<0 && errno!=EINPROGRESS){ close(fd); return -1; }

    // Wait connect
    int epc=epoll_create1(0);
    epoll_event ev{}; ev.events=EPOLLOUT; ev.data.fd=fd;
    epoll_ctl(epc,EPOLL_CTL_ADD,fd,&ev);
    epoll_event out{};
    int n=epoll_wait(epc,&out,1,5000);
    close(epc);
    if(n<=0){ close(fd); return -1; }
    int err=0; socklen_t elen=sizeof(err);
    getsockopt(fd,SOL_SOCKET,SO_ERROR,&err,&elen);
    if(err!=0){ close(fd); return -1; }
    return fd;
  };

  auto send_sub = [&](int fd){
    std::vector<uint8_t> msg;
    msg.reserve(1+2+symbols*2);
    msg.push_back(0xFF);
    msg.push_back((uint8_t)(symbols & 0xFF));
    msg.push_back((uint8_t)((symbols>>8) & 0xFF));
    for(uint16_t i=0;i<symbols;++i){
      msg.push_back((uint8_t)(i & 0xFF));
      msg.push_back((uint8_t)((i>>8) & 0xFF));
    }
    size_t off=0;
    while(off<msg.size()){
      ssize_t w=send(fd,msg.data()+off,msg.size()-off,MSG_NOSIGNAL);
      if(w>0) off+=(size_t)w;
      else if(w<0 && (errno==EAGAIN||errno==EWOULDBLOCK)) continue;
      else break;
    }
  };

  int fd=-1;
  uint32_t backoff_ms=100;
  while(fd<0){
    fd=connect_socket();
    if(fd<0){ usleep(backoff_ms*1000u); backoff_ms = (backoff_ms<5000)? backoff_ms*2:5000; }
  }
  send_sub(fd);

  int ep=epoll_create1(0);
  epoll_event ev{}; ev.events=EPOLLIN|EPOLLET; ev.data.fd=fd;
  epoll_ctl(ep,EPOLL_CTL_ADD,fd,&ev);

  std::vector<uint8_t> rbuf(1<<20);
  uint64_t msg_count=0;
  uint64_t start_ns=mdp::now_ns_mono();
  uint64_t last_ui_ns=start_ns;

  mdp::StreamParser parser([&](const mdp::ParsedMsg& m){
    uint64_t now=mdp::now_ns_epoch();
    if(now>m.hdr.ts_ns) lat.record(now-m.hdr.ts_ns);
    if((mdp::MsgType)m.hdr.type==mdp::MsgType::Quote)
      cache.update_quote(m.hdr.symbol_id,m.quote.bid,m.quote.bid_qty,m.quote.ask,m.quote.ask_qty,m.hdr.ts_ns);
    else if((mdp::MsgType)m.hdr.type==mdp::MsgType::Trade)
      cache.update_trade(m.hdr.symbol_id,m.trade.price,m.trade.qty,m.hdr.ts_ns);
    ++msg_count;
  });

  term_clear();

  while(true){
    epoll_event evs[8];
    int n=epoll_wait(ep,evs,8,50);
    if(n<0){
      if(errno==EINTR) continue;
      break;
    }
    for(int i=0;i<n;++i){
      if(evs[i].events&(EPOLLERR|EPOLLHUP)){
        close(fd);
        fd=-1;
      } else if(evs[i].events&EPOLLIN){
        while(true){
          ssize_t r=recv(fd,rbuf.data(),rbuf.size(),0);
          if(r>0){ parser.feed(rbuf.data(),(size_t)r); continue; }
          if(r==0){ close(fd); fd=-1; break; }
          if(errno==EAGAIN||errno==EWOULDBLOCK) break;
          close(fd); fd=-1; break;
        }
      }
    }

    if(fd<0){
      backoff_ms=100;
      while(fd<0){
        fd=connect_socket();
        if(fd<0){ usleep(backoff_ms*1000u); backoff_ms = (backoff_ms<5000)? backoff_ms*2:5000; }
      }
      send_sub(fd);
      epoll_ctl(ep,EPOLL_CTL_DEL, ev.data.fd, nullptr);
      ev.data.fd=fd;
      epoll_ctl(ep,EPOLL_CTL_ADD,fd,&ev);
    }

    uint64_t now=mdp::now_ns_mono();
    if(now - last_ui_ns >= 500000000ULL){
      last_ui_ns = now;
      double sec = (now-start_ns)/1e9;
      double rate = sec>0? msg_count/sec : 0.0;
      auto st = lat.stats();

      // top 10 by update_count
      struct Row{uint16_t sid; mdp::MarketState s;};
      std::vector<Row> rows;
      rows.reserve(cache.size());
      for(uint16_t i=0;i<symbols;++i) rows.push_back(Row{i, cache.snapshot(i)});
      std::partial_sort(rows.begin(), rows.begin()+std::min<size_t>(10, rows.size()), rows.end(),
        [](const Row&a,const Row&b){return a.s.update_count>b.s.update_count;});

      std::printf("\033[H");
      std::printf("=== NSE Market Data Feed Handler ===\n");
      std::printf("Uptime: %6.1fs | Messages: %llu | Rate: %.0f msg/s\n",
                  sec,(unsigned long long)msg_count,rate);
      std::printf("Seq gaps: %llu | Checksum errors: %llu\n",
                  (unsigned long long)parser.seq_gaps(),
                  (unsigned long long)parser.checksum_errors());
      std::printf("Latency approx (ns): p50=%llu p95=%llu p99=%llu p999=%llu\n",
                  (unsigned long long)st.p50,(unsigned long long)st.p95,(unsigned long long)st.p99,(unsigned long long)st.p999);
      std::printf("Symbol  Bid        Ask        LTP        Vol    Chg%%    Updates\n");
      std::printf("------------------------------------------------------------------\n");
      for(size_t i=0;i<std::min<size_t>(10, rows.size()); ++i){
        auto&s=rows[i].s;
        double mid = (s.best_bid>0 && s.best_ask>0)? (s.best_bid+s.best_ask)*0.5 : s.last_traded_price;
        double chg = (s.open_price>0)? ((mid-s.open_price)/s.open_price)*100.0 : 0.0;
        const char* col = (chg>=0)? "\033[32m":"\033[31m";
        std::printf("%5u  %9.2f  %9.2f  %9.2f  %6u  %s%6.2f%%\033[0m  %8llu\n",
          rows[i].sid, s.best_bid, s.best_ask, s.last_traded_price, s.last_traded_quantity,
          col, chg, (unsigned long long)s.update_count);
      }
      std::fflush(stdout);
    }
  }

  return 0;
}
