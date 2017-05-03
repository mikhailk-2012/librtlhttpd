/*
ESP8266 web server - platform-dependent routines, FreeRTOS version


Thanks to my collague at Espressif for writing the foundations of this code.
 */
#ifdef FREERTOS


//#include <esp8266.h>
#define ICACHE_FLASH_ATTR
#include <stdint.h>
#include <string.h>

#include "platform.h"
#include "httpd.h"
#include "httpd-platform.h"

#include "FreeRTOS.h"
#include "task.h"
#include "queue.h"
#include "semphr.h"
#include "sockets.h"
#include "timers.h"
#include "event_groups.h"
#include "lwip/tcp.h"
#include "lwip/memp.h"

#include "esp_comp.h"


#ifndef HTTPD_MIN_HEAP_SIZE
#define HTTPD_MIN_HEAP_SIZE (24*1024)
#endif

#ifndef HTTPD_MAX_TIME_WAIT_PCB
#define HTTPD_MAX_TIME_WAIT_PCB (HTTPD_MAX_CONNECTIONS*4)
#endif


static int httpPort;
static int httpMaxConnCt;
static xQueueHandle httpdMux;
volatile int8_t httpdRun= -1;
volatile uint16_t httpdTime=0;
volatile uint8_t httpdTimeUpdated=0;

static TimerHandle_t httpdPollTimer = NULL;

struct  RtosConnType{
	int fd;
	int port;
	uint8_t needWriteDoneNotif;
	uint8_t needsClose;
	uint8_t closeTimeout;
	char ip[4];
};

static RtosConnType rconn[HTTPD_MAX_CONNECTIONS];

static uint16_t ICACHE_FLASH_ATTR httpdAbsDelta(uint16_t a1, uint16_t a2) {
	if (a1 < a2)
		return a2-a1;
	return a1-a2;
}

int ICACHE_FLASH_ATTR httpdPlatSendData(ConnTypePtr conn, char *buff, int len) {
	conn->needWriteDoneNotif=1;
	return (write(conn->fd, buff, len)>=0);
}

void ICACHE_FLASH_ATTR httpdPlatDisconnect(ConnTypePtr conn) {
	conn->needsClose=1;
	conn->needWriteDoneNotif=1; //because the real close is done in the writable select code
}

void httpdPlatDisableTimeout(ConnTypePtr conn) {
	//Unimplemented for FreeRTOS
}


void httpdPlatSetCloseTimeout(ConnTypePtr conn) {
	conn->closeTimeout = 10;
}

//Set/clear global httpd lock.
void ICACHE_FLASH_ATTR httpdPlatLock() {
	xSemaphoreTakeRecursive(httpdMux, portMAX_DELAY);
}

void ICACHE_FLASH_ATTR httpdPlatUnlock() {
	xSemaphoreGiveRecursive(httpdMux);
}

#if MEMP_MEM_MALLOC==1
static void ICACHE_FLASH_ATTR httpdPlatCheckMaxTmTcp(uint32_t max_tm_tcp)
{
	struct tcp_pcb *pcb;
	int i = 0;
	vTaskSuspendAll();

	for (pcb = tcp_tw_pcbs; pcb != NULL; pcb = pcb->next) i++;

	dbg("platHttpServerTask: check %d tm pcb\n", i);

	if (i > max_tm_tcp) {
		i-=max_tm_tcp;
		while (i--) {
			struct tcp_pcb *inactive = NULL;
			for (pcb = tcp_tw_pcbs; pcb != NULL; pcb = pcb->next) {
				inactive = pcb;
			}
			if (inactive != NULL) {
				//dbg("platHttpServerTask: kill %d tm pcb\n", i);
				tcp_pcb_remove(&tcp_tw_pcbs, inactive);
				memp_free(MEMP_TCP_PCB, inactive);
			}
		}
	}
	xTaskResumeAll();
}
#else
static void ICACHE_FLASH_ATTR httpdPlatCheckMaxTmTcp(uint32_t max_tm_tcp)
{

}
#endif


static void httpdPollCallback(TimerHandle_t xTimer )
{
	httpdTime++;
	httpdTimeUpdated = 1;
}

#define RECV_BUF_SIZE 2048
static void platHttpServerTask(void *pvParameters) {
	int32 listenfd;
	int32 remotefd;
	int32 len;
	int32 ret;
	int x;
	int maxfdp = 0;
	char *precvbuf;
	fd_set readset,writeset;
	struct sockaddr name;
	struct timeval timeout;  // select timeout
	struct sockaddr_in server_addr;
	struct sockaddr_in remote_addr;
	uint8_t check_tm_tcp=255;
	uint16_t prev_httpd_time;

	httpdMux=xSemaphoreCreateRecursiveMutex();

	for (x=0; x<HTTPD_MAX_CONNECTIONS; x++) {
		rconn[x].fd=-1;
	}

	/* Construct local address structure */
	memset(&server_addr, 0, sizeof(server_addr)); /* Zero out structure */
	server_addr.sin_family = AF_INET;			/* Internet address family */
	server_addr.sin_addr.s_addr = INADDR_ANY;   /* Any incoming interface */
	server_addr.sin_len = sizeof(server_addr);  
	server_addr.sin_port = htons(httpPort); /* Local port */

	/* Create socket for incoming connections */
	do{
		listenfd = socket(AF_INET, SOCK_STREAM, 0);
		if (listenfd == -1) {
			httpd_error("platHttpServerTask: failed to create sock!");
			vTaskDelay(1000/portTICK_RATE_MS);
		}
	} while(listenfd == -1);

	/* Bind to the local port */
	do{
		ret = bind(listenfd, (struct sockaddr *)&server_addr, sizeof(server_addr));
		if (ret != 0) {
			httpd_error("platHttpServerTask: failed to bind!");
			vTaskDelay(1000/portTICK_RATE_MS);
		}
	} while(ret != 0);

	do{
		/* Listen to the local connection */
		ret = listen(listenfd, HTTPD_MAX_CONNECTIONS);
		if (ret != 0) {
			httpd_error("platHttpServerTask: failed to listen!");
			vTaskDelay(1000/portTICK_RATE_MS);
		}

	} while(ret != 0);

	httpdPollTimer= xTimerCreate
			( 		"httpdPollTimer",	// name
					500, 		// The timer period in ticks (1ms)
					pdTRUE,		// auto-reload
					(void *) 0,  // Id
					httpdPollCallback //callback function
			);
	xTimerStart(httpdPollTimer, 50);

	info("esphttpd: active and listening to connections.");
	httpdRun =1;
	while (httpdRun==1) {

		if (httpdTimeUpdated) {
			httpdTimeUpdated = 0;
			uint16_t delta = httpdAbsDelta(prev_httpd_time, httpdTime);
			prev_httpd_time = httpdTime;
			for(x=0; x<HTTPD_MAX_CONNECTIONS; x++) {
				if ((rconn[x].fd != -1) && (rconn[x].closeTimeout !=0)) {
					rconn[x].closeTimeout = (rconn[x].closeTimeout > delta)?
							rconn[x].closeTimeout - delta : 0;
					if (rconn[x].closeTimeout ==0) {
						httpdPlatDisconnect(&rconn[x]);
						httpd_error("platHttpServerTask: Connection fd=%d close timeout.",
								rconn[x].fd);
					}
				}
			} // for
		}


		// clear fdset, and set the select function wait time
		int socketsFull=1;
		maxfdp = 0;
		FD_ZERO(&readset);
		FD_ZERO(&writeset);
		timeout.tv_sec = 0;
		timeout.tv_usec = 250000l;

		for(x=0; x<HTTPD_MAX_CONNECTIONS; x++){
			if (rconn[x].fd!=-1) {
				FD_SET(rconn[x].fd, &readset);
				if (rconn[x].needWriteDoneNotif) FD_SET(rconn[x].fd, &writeset);
				if (rconn[x].fd>maxfdp) maxfdp=rconn[x].fd;
			} else {
				socketsFull=0;
			}
		}

		if (!socketsFull) {
			FD_SET(listenfd, &readset);
			if (listenfd>maxfdp) maxfdp=listenfd;
		}

		//polling all exist client handle,wait until readable/writable
		ret = select(maxfdp+1, &readset, &writeset, NULL, &timeout);
#if 1
		if (check_tm_tcp != 255) {
			httpdPlatCheckMaxTmTcp(check_tm_tcp);
			check_tm_tcp = 255;
		}
#endif

		if (ret > 0) {
			//See if we need to accept a new connection
			if (FD_ISSET(listenfd, &readset)) {
				if (system_get_free_heap_size() < HTTPD_MIN_HEAP_SIZE ) {
					warn("platHttpServerTask: low heap size.");
					check_tm_tcp = 0;
					continue;
				}

				len=sizeof(struct sockaddr_in);
				remotefd = accept(listenfd, (struct sockaddr *)&remote_addr, (socklen_t *)&len);
				if (remotefd<0) {
					warn("platHttpServerTask: Huh? Accept failed.");
					continue;
				}
				for(x=0; x<HTTPD_MAX_CONNECTIONS; x++) if (rconn[x].fd==-1) break;
				if (x==HTTPD_MAX_CONNECTIONS) {
					warn("platHttpServerTask: Huh? Got accept with all slots full.");
					close(remotefd);
					continue;
				}
				int keepAlive = 1; //enable keepalive
				int keepIdle = 60; //60s
				int keepInterval = 5; //5s
				int keepCount = 3; //retry times

				setsockopt(remotefd, SOL_SOCKET, SO_KEEPALIVE, (void *)&keepAlive, sizeof(keepAlive));
				setsockopt(remotefd, IPPROTO_TCP, TCP_KEEPIDLE, (void*)&keepIdle, sizeof(keepIdle));
				setsockopt(remotefd, IPPROTO_TCP, TCP_KEEPINTVL, (void *)&keepInterval, sizeof(keepInterval));
				setsockopt(remotefd, IPPROTO_TCP, TCP_KEEPCNT, (void *)&keepCount, sizeof(keepCount));

				rconn[x].fd=remotefd;
				rconn[x].needWriteDoneNotif=0;
				rconn[x].needsClose=0;
				rconn[x].closeTimeout=0;

				len=sizeof(name);
				getpeername(remotefd, &name, (socklen_t *)&len);
				struct sockaddr_in *piname=(struct sockaddr_in *)&name;

				rconn[x].port=piname->sin_port;
				memcpy(&rconn[x].ip, &piname->sin_addr.s_addr, sizeof(rconn[x].ip));

				httpdConnectCb(&rconn[x], rconn[x].ip, rconn[x].port);
				//os_timer_disarm(&connData[x].conn->stop_watch);
				//os_timer_setfn(&connData[x].conn->stop_watch, (os_timer_func_t *)httpserver_conn_watcher, connData[x].conn);
				//os_timer_arm(&connData[x].conn->stop_watch, STOP_TIMER, 0);
				dbg("httpserver acpt index %d sockfd %d!", x, remotefd);
			}

			//See if anything happened on the existing connections.
			for(x=0; x < HTTPD_MAX_CONNECTIONS; x++){
				//Skip empty slots
				if (rconn[x].fd==-1) continue;

				//Check for write availability first: the read routines may write needWriteDoneNotif while
				//the select didn't check for that.
				if (rconn[x].needWriteDoneNotif && FD_ISSET(rconn[x].fd, &writeset)) {
					rconn[x].needWriteDoneNotif=0; //Do this first, httpdSentCb may write something making this 1 again.
					if (rconn[x].needsClose) {
						//dbg("Stack size=%d", uxTaskGetStackHighWaterMark(NULL));
						//Do callback and close fd.
						httpdDisconCb(&rconn[x], rconn[x].ip, rconn[x].port);
						close(rconn[x].fd);
						rconn[x].fd=-1;
						check_tm_tcp = HTTPD_MAX_TIME_WAIT_PCB;
						continue;
					} else {
						httpdSentCb(&rconn[x], rconn[x].ip, rconn[x].port);
					}
				}

				if (FD_ISSET(rconn[x].fd, &readset)) {
					precvbuf=(char*)malloc(RECV_BUF_SIZE);
					if (precvbuf==NULL) {
						httpd_error("platHttpServerTask: memory exhausted!");
						httpdDisconCb(&rconn[x], rconn[x].ip, rconn[x].port);
						close(rconn[x].fd);
						rconn[x].fd=-1;
						check_tm_tcp =0;
						continue;
					}
					ret=recv(rconn[x].fd, precvbuf, RECV_BUF_SIZE,0);
					if (ret > 0) {
						//Data received. Pass to httpd.
						httpdRecvCb(&rconn[x], rconn[x].ip, rconn[x].port, precvbuf, ret);
					} else {
						//recv error, connection close
						httpdDisconCb(&rconn[x], rconn[x].ip, rconn[x].port);
						close(rconn[x].fd);
						rconn[x].fd=-1;
						check_tm_tcp = HTTPD_MAX_TIME_WAIT_PCB;
					}
					if (precvbuf) free(precvbuf);
					//dbg("Stack size=%d", uxTaskGetStackHighWaterMark(NULL));
				}
			}
		}
		else {
			// select() timeout
			dbg("platHttpServerTask: timeout");

		}
	}

#if 1
	//Deinit code
	/*release data connection*/
	for(x=0; x < HTTPD_MAX_CONNECTIONS; x++){
		//find all valid handle 
		if (rconn[x].fd == -1) continue;
		httpdDisconCb(&rconn[x], rconn[x].ip, rconn[x].port);
		close(rconn[x].fd);
		rconn[x].fd=-1;
		/*
		close(connData[x].conn->sockfd);
		connData[x].conn->sockfd = -1;
		connData[x].conn = NULL;
		if(connData[x].cgi!=NULL) connData[x].cgi(&connData[x]); //flush cgi data
		httpdRetireConn(&connData[x]);
		 */
	}

	/*release listen socket*/
	close(listenfd);
	xTimerDelete(httpdPollTimer, 50);
	vTaskDelay(100);
	httpdPlatCheckMaxTmTcp(check_tm_tcp);
	httpdRun = -1;
	vTaskDelete(NULL);

#endif
}

int8_t ICACHE_FLASH_ATTR httpdStop(uint8_t wait) {
	if (httpdRun == 1)
		httpdRun = 0;
	if (wait) {
		while (httpdRun != -1)
			vTaskDelay(10);
	}
	return httpdRun;
}

//Initialize listening socket, do general initialization
void ICACHE_FLASH_ATTR httpdPlatInit(int port, int maxConnCt) {
	httpPort=port;
	httpMaxConnCt=maxConnCt;
#ifdef ESP32
	xTaskCreate(platHttpServerTask, (const char *)"esphttpd", HTTPD_STACKSIZE, NULL, 4, NULL);
#else
	xTaskCreate(platHttpServerTask, (const signed char *)"rtlhttpd", HTTPD_STACKSIZE, NULL, 4, NULL);
#endif
}


#endif
