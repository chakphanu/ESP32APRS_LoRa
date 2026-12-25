/*
 Name:		ESP32C3_LoRa
 Created:	13-10-2023 14:27:23
 Author:	HS5TQA/Atten
 Github:	https://github.com/nakhonthai
 Facebook:	https://www.facebook.com/atten
 Support IS: host:aprs.nakhonthai.net port:14580 or aprs.hs5tqa.ampr.org:14580
 Support IS monitor: http://aprs.nakhonthai.net:14501 or http://aprs.hs5tqa.ampr.org:14501
*/
#include <Arduino.h>
#include <memory>
#include "webservice.h"
#include "api.h"
#include "api_about.h"
#include "api_memory.h"
#include "app/memory_ledger.h"
#include "api_log.h"
#include "api_commands.h"
#include "api_device.h"
#include "api_files.h"
#include "api_messages.h"
#include "api_settings.h"
#include "assets.h"
#include "config_files.h"
#include "firmware_online.h"
#include "job.h"
#include "login.h"
#include "firmware_upload.h"
#include "live_clients.h"
#include "log_page.h"
#include "realtime.h"
#include "request_guard.h"
#include <LibAPRSesp.h>
#include "core/features.h"
#include "config/second_radio.h"

// Send an HTML page that was built in a heap buffer without asking
// AsyncWebServer to make yet another copy of it. AsyncWebServerResponse keeps
// the page alive until the last byte is sent and then releases it, so peak heap
// usage for a page drops from (buffer + copy) to just the buffer.
AsyncWebServerResponse *beginHtmlResponse(AsyncWebServerRequest *request, char *html, size_t len)
{
	if (html == NULL)
		return NULL;
	std::shared_ptr<char> holder(html, [](char *p)
								 { free(p); });
	AsyncWebServerResponse *response = request->beginResponse(
		"text/html", len,
		[holder, len](uint8_t *buffer, size_t maxLen, size_t index) -> size_t
		{
			if (index >= len)
				return 0;
			size_t count = len - index;
			if (count > maxLen)
				count = maxLen;
			memcpy(buffer, holder.get() + index, count);
			return count;
		});
	return response;
}

AsyncWebServer async_server(80);
AsyncWebServer async_websocket(81);

void notFound(AsyncWebServerRequest *request)
{
	request->send(404, "text/plain", "Not found");
}

static fw::web::RealtimeMailbox realtimeInbox;

// The modem of the radio that has received the packet.
static bool isLora(const rfRxInfoType &rf)
{
	if (const auto *const second = secondRadio(config); second && rf.rfch == 2)
		return second->mode == RF_MODE_LoRa;
	return config.rf.mode == RF_MODE_LoRa;
}

void handle_realtime(AsyncWebServerRequest *request)
{
	fw::web::RealtimeFrame frame;
	const bool active = realtimeInbox.take(frame);
	const size_t capacity = fw::web::realtimeCapacity(frame.length);
	std::unique_ptr<char, decltype(&free)> json(static_cast<char *>(malloc(capacity)), free);
	if (!json)
	{
		request->send(500, "text/plain", "Out of memory");
		return;
	}
	const size_t length = fw::web::formatRealtime(json.get(), capacity, frame.raw, frame.length,
	                                             frame.rf, isLora(frame.rf), active, time(nullptr));
	if (!length)
	{
		request->send(500, "text/plain", "Unable to format packet");
		return;
	}

	// The async response owns the buffer until the final byte is sent.
	request->send(beginHtmlResponse(request, json.release(), length));
}

void handle_ws(const String &tnc2, const rfRxInfoType &rf, bool active)
{
	// A KISS frame must not consume an RF event pending for HTTP.
	if (active)
		realtimeInbox.publish(tnc2.c_str(), tnc2.length(), rf);

	// Only taskAPRS calls this function. showLive copies the completed message.
	static std::unique_ptr<char[]> json;
	if (!fw::web::someoneWatches(fw::web::Live::Packet))
	{
		if (json)
		{
			json.reset();
			fw::memory::noteBlock("Live packet view (web)", nullptr, 0);
		}
		return;
	}
	constexpr size_t capacity = fw::web::realtimeCapacity(fw::aprs::tnc2Capacity);
	if (!json)
	{
		json.reset(new (std::nothrow) char[capacity]);
		fw::memory::noteBlock("Live packet view (web)", json.get(), capacity);
	}
	if (!json)
		return;

	const size_t length = fw::web::formatRealtime(json.get(), capacity, tnc2.c_str(), tnc2.length(),
	                                             rf, isLora(rf), active, time(nullptr));
	if (length)
		fw::web::showLive(fw::web::Live::Packet, json.get(), length);
}

bool webServiceBegin = true;
void webService()
{
	if (webServiceBegin)
	{
		webServiceBegin = false;
	}
	else
	{
		return;
	}
	const fw::memory::Estimate estimate("Web server");
	// The first handler, so it sees every request before a route does.
	fw::web::guardRequests(async_server);

	// web client handlers
	async_server.on("/", HTTP_GET, [](AsyncWebServerRequest *request)
					{ request->redirect("/app"); });
	async_server.on("/logout", HTTP_GET, fw::web::endLogin);
	if constexpr (fw::feature::vpn)
		async_server.on("/vpn", HTTP_GET, [](AsyncWebServerRequest *request)
						{ request->redirect("/app#/vpn"); });
	if constexpr (fw::feature::mqtt)
		async_server.on("/mqtt", HTTP_GET, [](AsyncWebServerRequest *request)
						{ request->redirect("/app#/mqtt"); });
	async_server.on("/msg", HTTP_GET, [](AsyncWebServerRequest *request)
					{ request->redirect("/app#/messages"); });
	async_server.on("/mod", HTTP_GET, [](AsyncWebServerRequest *request)
					{ request->redirect("/app#/mod"); });
	async_server.on("/igate", HTTP_GET, [](AsyncWebServerRequest *request)
					{ request->redirect("/app#/igate"); });
	async_server.on("/digi", HTTP_GET, [](AsyncWebServerRequest *request)
					{ request->redirect("/app#/digi"); });
	async_server.on("/tracker", HTTP_GET, [](AsyncWebServerRequest *request)
					{ request->redirect("/app#/tracker"); });
	async_server.on("/tlm", HTTP_GET, [](AsyncWebServerRequest *request)
					{ request->redirect("/app#/tlm"); });
	async_server.on("/system", HTTP_GET, [](AsyncWebServerRequest *request)
					{ request->redirect("/app#/system"); });
	async_server.on("/wireless", HTTP_GET, [](AsyncWebServerRequest *request)
					{ request->redirect("/app#/wifi"); });
	async_server.on("/dashboard", HTTP_GET, [](AsyncWebServerRequest *request)
					{ request->redirect("/app#/dashboard"); });
	// Kept for bookmarks of the pages that moved to web/.
	async_server.on("/tnc2", HTTP_GET, [](AsyncWebServerRequest *request)
					{ request->redirect("/app#/packets"); });
	async_server.on("/gnss", HTTP_GET, [](AsyncWebServerRequest *request)
					{ request->redirect("/app#/gnss"); });
	async_server.on("/radio", HTTP_GET, [](AsyncWebServerRequest *request)
					{ request->redirect("/app#/radio"); });
	async_server.on("/wx", HTTP_GET, [](AsyncWebServerRequest *request)
					{ request->redirect("/app#/wx"); });
	async_server.on("/sensor", HTTP_GET, [](AsyncWebServerRequest *request)
					{ request->redirect("/app#/sensor"); });
	async_server.on("/realtime", HTTP_GET, [](AsyncWebServerRequest *request)
					{ handle_realtime(request); });
	async_server.on("/about", HTTP_GET, [](AsyncWebServerRequest *request)
					{ request->redirect("/app#/about"); });
	fw::web::registerAssets(async_server);
	fw::web::registerApi(async_server);
	fw::web::registerSettingsApi(async_server);
	fw::web::registerCommandsApi(async_server);
	fw::web::registerMessagesApi(async_server);
	fw::web::registerDeviceApi(async_server);
	fw::web::registerAboutApi(async_server);
	fw::web::registerMemoryApi(async_server);
	if constexpr (fw::feature::syslog)
		fw::web::registerLogApi(async_server);
	fw::web::registerJobs(async_server);
	fw::web::registerOnlineUpdate(async_server);
	fw::web::registerFilesApi(async_server);
	async_server.on("/storage", HTTP_GET, [](AsyncWebServerRequest *request)
					{ request->redirect("/app#/files"); });
	if constexpr (fw::feature::logFile)
		async_server.on("/logram", HTTP_GET, fw::web::handleRamLog);
	// Route to handle the file upload
	async_server.on("/upload", HTTP_POST, fw::web::finishUpload, fw::web::handleUpload);

	async_server.on("/update", HTTP_POST, fw::web::finishFirmware, fw::web::handleFirmware);

	fw::web::registerLive(async_websocket);

	async_server.onNotFound(notFound);
	async_server.begin();
	async_websocket.begin();
}
