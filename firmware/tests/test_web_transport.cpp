#include <cassert>
#include <string>
#include <functional>
#define PCSTATS_WEB_TEST
#include "web_transport.h"
using namespace pcstats_web;
static std::string exchange(Server& srv,const std::string& req,std::function<void()> pump){
  int pair[2];assert(socketpair(AF_UNIX,SOCK_STREAM,0,pair)==0);
  std::atomic<bool> done{false};
  std::thread worker([&]{srv.testClient(pair[0]);shutdown(pair[0],SHUT_RDWR);close(pair[0]);done.store(true);});
  assert(send(pair[1],req.data(),req.size(),0)==int(req.size()));
  std::string reply;char b[4096];fcntl(pair[1],F_SETFL,O_NONBLOCK);
  for(unsigned n=0;n<5000&&!done.load();++n){
    if(srv.pending())pump();
    int bytes=recv(pair[1],b,sizeof(b),0);if(bytes>0)reply.append(b,size_t(bytes));
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
  assert(done.load());worker.join();
  for(;;){int n=recv(pair[1],b,sizeof(b),0);if(n<=0)break;reply.append(b,size_t(n));}
  close(pair[1]);return reply;
}
int main(){
  Server srv;char buf[BUFFER_BYTES]{};srv.buffer=buf;srv.identity();
  const std::string key=srv.key();
  const std::string auth="X-PCStats-Key: "+key+"\r\n";
  auto never=[](){assert(false);};
  auto root=exchange(srv,"GET / HTTP/1.1\r\nHost: localhost\r\n\r\n",never);
  assert(root.find("200 OK")!=std::string::npos&&root.find("Content-Encoding: gzip")!=std::string::npos);
  auto unauthorized=exchange(srv,"GET /api/status HTTP/1.1\r\nHost: localhost\r\n\r\n",never);
  assert(unauthorized.find("401 Unauthorized")!=std::string::npos);
  auto invalid=exchange(srv,"GET /api/status HTTP/1.1\r\n"+auth+"Transfer-Encoding: chunked\r\n\r\n",never);
  assert(invalid.find("400 Bad Request")!=std::string::npos);
  auto status=exchange(srv,"GET /api/status HTTP/1.1\r\n"+auth+"\r\n",[&]{
    assert(srv.request.job==Job::Http&&!srv.request.post&&!strcmp(srv.request.path,"/api/status"));
    strcpy(buf,"{\"ok\":true}");srv.reply={};srv.reply.length=strlen(buf);srv.complete();
  });
  assert(status.find("{\"ok\":true}")!=std::string::npos);
  const std::string body="wifi\nSSID\nsecret pass";
  auto post=exchange(srv,"POST /api/settings HTTP/1.1\r\n"+auth+"Content-Length: "+std::to_string(body.size())+"\r\n\r\n"+body,[&]{
    assert(srv.request.post&&srv.request.body==body);srv.reply={};srv.complete();
  });assert(post.find("200 OK")!=std::string::npos);
  for(bool fail:{false,true}){
    unsigned next=0,end=0;
    auto csv=exchange(srv,"GET /api/flash.csv HTTP/1.1\r\n"+auth+"\r\n",[&]{
      srv.reply={};
      if(srv.request.job==Job::Http){srv.reply.stream=true;strcpy(srv.reply.filename,"test.csv");}
      else if(srv.request.job==Job::Next){++next;if(fail)srv.reply.code=503;else{strcpy(buf,"a,b\r\n");srv.reply.length=strlen(buf);srv.reply.done=true;}}
      else ++end;
      srv.complete();
    });
    assert(next==1&&end==1&&csv.find("Transfer-Encoding: chunked")!=std::string::npos);
    assert((csv.find("5\r\na,b\r\n\r\n0\r\n\r\n")!=std::string::npos)==!fail);
  }
  // Exercise the actual header parser, login, token and password settings mailbox.
  auto login=[&](Server& server,const std::string& credential){
    return exchange(server,"POST /api/login HTTP/1.1\r\nX-PCStats-Key: "+credential+"\r\nContent-Length: 0\r\n\r\n",never);
  };
  auto tokenOf=[](const std::string& response){
    const std::string prefix="{\"session\":\"";auto i=response.find(prefix);assert(i!=std::string::npos);return response.substr(i+prefix.size(),32);
  };
  auto simplePump=[&](){srv.reply={};srv.complete();};
  auto access=[&](const std::string& credential,std::function<void()> pump){
    return exchange(srv,"GET /api/status HTTP/1.1\r\nX-PCStats-Key: "+credential+"\r\n\r\n",pump);
  };
  const std::string initial=tokenOf(login(srv,key));
  assert(initial.size()==32&&access(initial,simplePump).find("200 OK")!=std::string::npos);
  const std::string password="A Unique-PaSSword 42!";
  const std::string command="set\n"+password;
  PasswordRecord stored{};
  auto set=exchange(srv,"POST /api/password HTTP/1.1\r\nX-PCStats-Key: "+initial+"\r\nContent-Length: "+std::to_string(command.size())+"\r\n\r\n"+command,[&]{
    assert(srv.request.passwordAction==PasswordAction::Set&&srv.request.password.valid());
    assert(!srv.request.body[0]);stored=srv.request.password;srv.setPassword(stored);srv.reply={};srv.complete();
  });
  assert(set.find("200 OK")!=std::string::npos&&srv.passwordConfigured()&&set.find(password)==std::string::npos);
  assert(access(initial,never).find("401 Unauthorized")!=std::string::npos);
  assert(access(password,never).find("401 Unauthorized")!=std::string::npos);
  const auto active=tokenOf(login(srv,password));assert(active!=initial);
  assert(access(active,simplePump).find("200 OK")!=std::string::npos);
  assert(login(srv,"a unique-password 42!").find("401 Unauthorized")!=std::string::npos);
  assert(login(srv,password).find("429 Too Many Requests")!=std::string::npos);
  // Recovery code keeps working during password guessing cooldown.
  assert(tokenOf(login(srv,key))==active);
  assert(tokenOf(login(srv,password))==active);
  Server rebooted;rebooted.identity();rebooted.setPassword(stored);assert(rebooted.passwordConfigured());
  assert(login(rebooted,active).find("401 Unauthorized")!=std::string::npos);
  assert(tokenOf(login(rebooted,rebooted.key()))!=active);
  assert(login(rebooted,password).find("200 OK")!=std::string::npos);
  auto clear=exchange(srv,"POST /api/password HTTP/1.1\r\nX-PCStats-Key: "+active+"\r\nContent-Length: 5\r\n\r\nclear",[&]{
    assert(srv.request.passwordAction==PasswordAction::Clear);srv.setPassword({});srv.reply={};srv.complete();
  });
  assert(clear.find("200 OK")!=std::string::npos&&!srv.passwordConfigured());
  assert(access(active,never).find("401 Unauthorized")!=std::string::npos);
  assert(login(srv,password).find("401 Unauthorized")!=std::string::npos);
  assert(login(srv,key).find("200 OK")!=std::string::npos);
  puts("PASS actual web HTTP transport: gzip, access code, strict request parsing, mailbox, CSV completion/truncation");
}
