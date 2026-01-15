
#include <time.h>
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/tcp.h>
#include <sys/epoll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cmath>
#include <cstdio>
#include <cstring>
#include <random>
#include <string>
#include <unordered_map>
#include <vector>

#include "../common/protocol.h"
#include "../common/time.h"

using mdp::MsgHeader;
using mdp::MsgType;

static int set_nonblocking(int fd) {
  int flags = fcntl(fd, F_GETFL, 0);
  if (flags == -1) return -1;
  return fcntl(fd, F_SETFL, flags | O_NONBLOCK);
}
static bool set_tcp_nodelay(int fd) {
  int on = 1;
  return setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &on, sizeof(on)) == 0;
}

struct Client {
  int fd = -1;
  std::vector<uint8_t> out;
  size_t out_off = 0;
};

struct SymState { double price; double mu; double sigma; };

static double box_muller(std::mt19937_64& rng) {
  std::uniform_real_distribution<double> unif(0.0, 1.0);
  double u1=0.0; while (u1<=0.0) u1=unif(rng);
  double u2=unif(rng);
  return std::sqrt(-2.0*std::log(u1))*std::cos(2.0*M_PI*u2);
}

static size_t build_quote(uint8_t* dst, uint32_t seq, uint64_t ts, uint16_t sid,
                          double bid, uint32_t bidq, double ask, uint32_t askq) {
  MsgHeader h{static_cast<uint16_t>(MsgType::Quote), seq, ts, sid};
  std::memcpy(dst, &h, sizeof(h));
  mdp::QuotePayload p{bid, bidq, ask, askq};
  std::memcpy(dst + mdp::HEADER_SIZE, &p, sizeof(p));
  uint32_t ck = mdp::xor_checksum(dst, mdp::QUOTE_SIZE - mdp::CHECKSUM_SIZE);
  std::memcpy(dst + (mdp::QUOTE_SIZE - mdp::CHECKSUM_SIZE), &ck, sizeof(ck));
  return mdp::QUOTE_SIZE;
}
static size_t build_trade(uint8_t* dst, uint32_t seq, uint64_t ts, uint16_t sid,
                          double px, uint32_t qty) {
  MsgHeader h{static_cast<uint16_t>(MsgType::Trade), seq, ts, sid};
  std::memcpy(dst, &h, sizeof(h));
  mdp::TradePayload p{px, qty};
  std::memcpy(dst + mdp::HEADER_SIZE, &p, sizeof(p));
  uint32_t ck = mdp::xor_checksum(dst, mdp::TRADE_SIZE - mdp::CHECKSUM_SIZE);
  std::memcpy(dst + (mdp::TRADE_SIZE - mdp::CHECKSUM_SIZE), &ck, sizeof(ck));
  return mdp::TRADE_SIZE;
}

static void usage(const char* a0){
  std::fprintf(stderr,"Usage: %s --port 9876 --symbols 500 --tps 100000\n",a0);
}

int main(int argc,char** argv){
  uint16_t port=9876;
  size_t symbols=500;
  uint32_t tps=100000;
  for(int i=1;i<argc;++i){
    std::string a=argv[i];
    if(a=="--port"&&i+1<argc) port=(uint16_t)std::stoi(argv[++i]);
    else if(a=="--symbols"&&i+1<argc) symbols=(size_t)std::stoul(argv[++i]);
    else if(a=="--tps"&&i+1<argc) tps=(uint32_t)std::stoul(argv[++i]);
    else { usage(argv[0]); return 1; }
  }

  int lfd=socket(AF_INET,SOCK_STREAM,0);
  if(lfd<0){perror("socket");return 1;}
  int one=1; setsockopt(lfd,SOL_SOCKET,SO_REUSEADDR,&one,sizeof(one));
  set_nonblocking(lfd);

  sockaddr_in addr{}; addr.sin_family=AF_INET; addr.sin_addr.s_addr=htonl(INADDR_ANY); addr.sin_port=htons(port);
  if(bind(lfd,(sockaddr*)&addr,sizeof(addr))<0){perror("bind");return 1;}
  if(listen(lfd,1024)<0){perror("listen");return 1;}

  int ep=epoll_create1(0);
  epoll_event ev{}; ev.events=EPOLLIN; ev.data.fd=lfd;
  epoll_ctl(ep,EPOLL_CTL_ADD,lfd,&ev);

  std::random_device rd; std::mt19937_64 rng(rd());
  std::uniform_real_distribution<double> p0(100.0,5000.0);
  std::uniform_real_distribution<double> sig(0.01,0.06);
  std::uniform_real_distribution<double> unif(0.0,1.0);
  std::uniform_int_distribution<int> sympick(0,(int)symbols-1);
  std::uniform_int_distribution<uint32_t> qtyd(1,5000);

  std::vector<SymState> syms(symbols);
  for(size_t i=0;i<symbols;++i){ syms[i].price=p0(rng); syms[i].mu=0.0; syms[i].sigma=sig(rng); }

  std::unordered_map<int,Client> clients;
  uint32_t seq=0;

  uint64_t next_ns = mdp::now_ns_mono();
  uint64_t interval = (tps? (1000000000ULL/tps):10000ULL);
  uint8_t msgbuf[mdp::QUOTE_SIZE];

  std::fprintf(stderr,"[server] port=%u symbols=%zu tps=%u\n",port,symbols,tps);

  while(true){
    // epoll wait short timeout to interleave generation
    epoll_event evs[64];
    int n = epoll_wait(ep, evs, 64, 0);

    for(int i=0;i<n;++i){
      int fd = evs[i].data.fd;
      if(fd==lfd){
        while(true){
          sockaddr_in caddr{}; socklen_t clen=sizeof(caddr);
          int cfd=accept4(lfd,(sockaddr*)&caddr,&clen,SOCK_NONBLOCK);
          if(cfd<0){
            if(errno==EAGAIN||errno==EWOULDBLOCK) break;
            perror("accept"); break;
          }
          set_tcp_nodelay(cfd);
          epoll_event cev{}; cev.events=EPOLLIN|EPOLLOUT|EPOLLET; cev.data.fd=cfd;
          epoll_ctl(ep,EPOLL_CTL_ADD,cfd,&cev);
          clients[cfd]=Client{cfd,{},0};
          std::fprintf(stderr,"[server] client fd=%d\n",cfd);
        }
      } else {
        if(evs[i].events & (EPOLLHUP|EPOLLERR)){
          close(fd); clients.erase(fd); continue;
        }
        // drain reads (ignore)
        if(evs[i].events & EPOLLIN){
          char tmp[256];
          while(true){
            ssize_t r=recv(fd,tmp,sizeof(tmp),0);
            if(r>0) continue;
            if(r==0){ close(fd); clients.erase(fd); break; }
            if(errno==EAGAIN||errno==EWOULDBLOCK) break;
            close(fd); clients.erase(fd); break;
          }
        }
        // flush pending
        if(evs[i].events & EPOLLOUT){
          auto it=clients.find(fd); if(it==clients.end()) continue;
          Client& c=it->second;
          while(c.out_off<c.out.size()){
            ssize_t w=send(fd,c.out.data()+c.out_off,c.out.size()-c.out_off,MSG_NOSIGNAL);
            if(w>0){ c.out_off+=(size_t)w; continue; }
            if(w<0 && (errno==EAGAIN||errno==EWOULDBLOCK)) break;
            close(fd); clients.erase(fd); break;
          }
          if(it!=clients.end() && c.out_off==c.out.size()){ c.out.clear(); c.out_off=0; }
        }
      }
    }

    // generate ticks
    uint64_t now = mdp::now_ns_mono();
    if(now >= next_ns){
      next_ns += interval;
      uint16_t sid = (uint16_t)sympick(rng);
      SymState& s=syms[sid];
      const double dt=0.001;
      double z=box_muller(rng);
      s.price = s.price * std::exp((s.mu-0.5*s.sigma*s.sigma)*dt + s.sigma*std::sqrt(dt)*z);
      if(s.price<1.0) s.price=1.0;
      double spread = s.price*(0.0005+unif(rng)*0.0015);
      double bid=s.price-spread*0.5, ask=s.price+spread*0.5;
      uint64_t ts=mdp::now_ns_epoch();

      size_t len=0;
      if(unif(rng)<0.70) len=build_quote(msgbuf,++seq,ts,sid,bid,qtyd(rng),ask,qtyd(rng));
      else len=build_trade(msgbuf,++seq,ts,sid,bid+unif(rng)*(ask-bid),qtyd(rng));

      for(auto it=clients.begin(); it!=clients.end(); ){
        Client& c=it->second;
        if(c.out.empty()){
          ssize_t w=send(c.fd,msgbuf,len,MSG_NOSIGNAL);
          if(w==(ssize_t)len){ ++it; continue; }
          if(w>=0){ c.out.assign(msgbuf+w,msgbuf+len); c.out_off=0; ++it; continue; }
          if(errno==EAGAIN||errno==EWOULDBLOCK){ c.out.assign(msgbuf,msgbuf+len); c.out_off=0; ++it; continue; }
          close(c.fd); it=clients.erase(it); continue;
        } else {
          if(c.out.size() + len <= (4u<<20)) c.out.insert(c.out.end(), msgbuf, msgbuf+len);
          else { close(c.fd); it=clients.erase(it); continue; }
          ++it;
        }
      }
    }
  }
  return 0;
}
