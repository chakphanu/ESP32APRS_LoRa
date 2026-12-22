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
#include <esp_task_wdt.h>
#include <memory>
#include "webservice.h"
#include "app/statistics.h"
#include "board/battery_state.h"
#include "board/power_state.h"
#include "bus/uart.h"
#include "app/power_activity.h"
#include "config_persistence.h"
#include "sensors/fan.h"
#include "position/gnss.h"
#include "position/ui.h"
#include "api.h"
#include "api_commands.h"
#include "api_device.h"
#include "api_settings.h"
#include "file_table.h"
#include "assets.h"
#include "config_files.h"
#include "app/firmware_update.h"
#include "firmware_upload.h"
#include "html_escape.h"
#include "insecure_bar.h"
#include "login.h"
#include "api_messages.h"
#include "messaging/signed_at.h"
#include "live_clients.h"
#ifdef LOG_FILE
#include "log_page.h"
#include "storage/log_store.h"
#endif
#include "network/ntp.h"
#include "network/wifi.h"
#include "network/mqtt.h"
#include "network/ppp.h"
#include "realtime.h"
#include "request_guard.h"
#include "base64.hpp"
#include "wireguard_vpn.h"
#include <LibAPRSesp.h>
#include <parse_aprs.h>
#include "aprs/symbol.h"
#include "board/tsens.h"
#include "esp_wifi.h"
#include "esp_heap_caps.h"
#include <ArduinoJson.h>

// Helper function to allocate memory with PSRAM support
char *allocateStringMemory(size_t size)
{
	if (size == 0)
		return NULL;
	if (psramFound())
	{
		// Overallocate a little in PSRAM to absorb HTML growth while building the
		// page. The internal-RAM fallback keeps the exact size because internal
		// heap is far more limited.
		size_t psramSize = size * 2;
		char *ptr = (char *)ps_malloc(psramSize);
		if (ptr != NULL)
		{
			memset(ptr, 0, psramSize); // Initialize memory to zero
			return ptr;
		}
	}
	// Regular heap allocation
	char *fallback = (char *)calloc(size, sizeof(char));
	if (fallback != NULL)
		memset(fallback, 0, size); // Initialize memory to zero
	return fallback;
}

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

// Helper function to format integers to string using allocateStringMemory
char *intToString(int value)
{
	char *str = allocateStringMemory(12); // Enough for a 32-bit integer + null terminator
	if (str != NULL)
	{
		sprintf(str, "%d", value);
	}
	return str;
}

// Helper function to format floats to string using allocateStringMemory
char *floatToString(float value, int decimals)
{
	char *str = allocateStringMemory(20); // Enough for most float values
	if (str != NULL)
	{
		switch (decimals)
		{
		case 0:
			sprintf(str, "%.0f", value);
			break;
		case 1:
			sprintf(str, "%.1f", value);
			break;
		case 2:
			sprintf(str, "%.2f", value);
			break;
		case 3:
			sprintf(str, "%.3f", value);
			break;
		default:
			sprintf(str, "%.2f", value);
			break;
		}
	}
	return str;
}

// Helper function to convert Arduino String to char* using allocateStringMemory
char *StringToCharPtr(const String &str)
{
	size_t len = str.length() + 1; // +1 for null terminator
	char *charPtr = allocateStringMemory(len);
	if (charPtr != NULL)
	{
		strcpy(charPtr, str.c_str());
	}
	return charPtr;
}

AsyncWebServer async_server(80);
AsyncWebServer async_websocket(81);

#ifdef PPPOS
#include <PPP.h>
#endif

char *webString;


#ifdef SDCARD
#include "storage/sd.h"
#include <SD.h>
#endif

// #ifdef OLED
// #ifdef SH1106
// extern Adafruit_SH1106 display;
// #else
// extern Adafruit_SSD1306 display;
// #endif
// #endif // OLED

void serviceHandle()
{
	// server.handleClient();
}

void notFound(AsyncWebServerRequest *request)
{
	request->send(404, "text/plain", "Not found");
}

void handle_logout(AsyncWebServerRequest *request)
{
	String webString = "Log out";
	request->send(200, "text/html",webString);
}

void setMainPage(AsyncWebServerRequest *request)
{
	if (!fw::web::loggedIn(request))
	{
		return request->requestAuthentication();
	}

	// Using dynamic memory allocation instead of String
	char *webString = allocateStringMemory(14336); // Initial buffer size, adjust as needed
	if (!webString)
	{
		request->send(503, "text/html", "<h3>Device busy, please reload</h3>");
		return; // Memory allocation failed
	}

	strcpy(webString,
		"<!DOCTYPE html>\n<html lang=\"en\">\n<head>\n"
		"<meta name=\"robots\" content=\"index\" />\n"
		"<meta name=\"robots\" content=\"follow\" />\n"
		"<meta name=\"language\" content=\"English\" />\n"
		"<meta http-equiv=\"Content-Type\" content=\"text/html; charset=utf-8\" />\n"
		"<meta name=\"GENERATOR\" content=\"configure 20240418\" />\n"
		"<meta name=\"Author\" content=\"Mr.Somkiat Nakhonthai (HS5TQA)\" />\n"
		"<meta name=\"Description\" content=\"Web Embedded Configuration\" />\n"
		"<meta name=\"KeyWords\" content=\"ESP32,ESP32C3,AFSK,APRS\" />\n"
		"<meta http-equiv=\"Cache-Control\" content=\"no-cache, no-store, must-revalidate\" />\n"
		"<meta http-equiv=\"pragma\" content=\"no-cache\" />\n"
		"<link rel=\"shortcut icon\" href=\"http://aprs.nakhonthai.com/favicon.ico\" type=\"image/x-icon\" />\n"
		"<meta http-equiv=\"Expires\" content=\"0\" />\n");

	char temp_buffer[512];
	if (strlen(config.host_name) > 0)
	{
		snprintf(temp_buffer, sizeof(temp_buffer), "<title>%s</title>\n", fw::web::escaped(config.host_name).text);
		strcat(webString, temp_buffer);
	}
	else
	{
		strcat(webString, "<title>ESP32APRS_LoRa</title>\n");
	}

	strcat(webString,
		"<link rel=\"stylesheet\" type=\"text/css\" href=\"style.css\" />\n"
		"<script src=\"/jquery-3.7.1.js\"></script>\n"
		"<script type=\"text/javascript\">\n"
		// Load a tab; the device can be momentarily out of memory while
		// streaming another page, so retry instead of leaving the tab blank.
		"function loadTab(url, tries) {\n"
		"tries = tries || 0;\n"
		"$('#contentmain').load(url, function (resp, status) {\n"
		"if (status === 'error' && tries < 3) {\n"
		"setTimeout(function () { loadTab(url, tries + 1); }, 400 + tries * 400);\n"
		"}\n"
		"});\n"
		"}\n"
		"function selectTab(evt, tabName) {\n"
		"var i, tabcontent, tablinks;\n"
		"tablinks = document.getElementsByClassName(\"nav-tabs\");\n"
		"for (i = 0; i < tablinks.length; i++) {\n"
		"tablinks[i].className = tablinks[i].className.replace(\" active\", \"\");\n"
		"}\n"
		"\n"
		"//document.getElementById(tabName).style.display = \"block\";\n"
		"if (tabName == 'File') {\n"
		"loadTab(\"/storage\");\n"
		"} else if (tabName == 'About') {\n"
		"loadTab(\"/about\");\n"
		"}\n"
		"\n"
		"if (evt != null) evt.currentTarget.className += \" active\";\n"
		"}\n");
	strcat(webString,
		"</script>\n"
		"</head>\n");
	// strcat(webString, "\n");
	strcat(webString,
		// The new pages link to a tab by its name, such as /#IGATE.
		"<body onload=\"location.hash ? selectTab(null, location.hash.slice(1)) : location.replace('/app')\">\n");
	fw::web::appendInsecureBar(webString);
	strcat(webString,
		"<div class=\"container\">\n"
		"<div class=\"header\">\n");
	// strcat(webString, "<div style=\"font-size: 8px; text-align: right; padding-right: 8px;\">ESP32IGate Firmware V" + String(VERSION) + "</div>\n");
	// strcat(webString, "<div style=\"font-size: 8px; text-align: right; padding-right: 8px;\"><a href=\"/logout\">[LOG OUT]</a></div>\n");
	if (strlen(config.host_name) > 0)
	{
		snprintf(temp_buffer, sizeof(temp_buffer), "<h1>%s</h1>\n", fw::web::escaped(config.host_name).text);
		strcat(webString, temp_buffer);
	}
	else
	{
		strcat(webString, "<h1>ESP32APRS_LoRa</h1>\n");
	}
	strcat(webString,
		"<div style=\"font-size: 8px; text-align: right; padding-right: 8px;\"><a href=\"/app\">[NEW PAGES]</a> <a href=\"/logout\">[LOG OUT]</a></div>\n"
		"<div class=\"row\">\n"
		"<ul class=\"nav nav-tabs\" style=\"margin: 5px;\">\n"
		"<button class=\"nav-tabs\" onclick=\"location = '/app'\">DashBoard</button>\n");
	strcat(webString,
		"<button class=\"nav-tabs\" onclick=\"selectTab(event, 'File')\">File</button>\n"
		"<button class=\"nav-tabs\" onclick=\"selectTab(event, 'About')\">About</button>\n"
		"</ul>\n"
		"</div>\n"
		"</div>\n"
		"\n");

	strcat(webString,
		"<div class=\"contentwide\" id=\"contentmain\"  style=\"font-size: 2pt;\">\n"
		"\n"
		"</div>\n"
		"<br />\n"
		"<div class=\"footer\">\n"
		"ESP32APRS_LoRa Web Configuration<br />Copy right ยฉ2024.\n"
		"<br />\n"
		"</div>\n"
		"</div>\n"
		"<!-- <script type=\"text/javascript\" src=\"/nice-select.min.js\"></script> -->\n"
		"<script type=\"text/javascript\">\n"
		"var selectize = document.querySelectorAll('select')\n"
		"var options = { searchable: true };\n"
		"selectize.forEach(function (select) {\n"
		"if (select.length > 30 && null === select.onchange && !select.name.includes(\"ExtendedId\")) {\n"
		"select.classList.add(\"small\", \"selectize\");\n"
		"tabletd = select.closest('td');\n"
		"tabletd.style.cssText = 'overflow-x:unset';\n"
		"NiceSelect.bind(select, options);\n"
		"}\n"
		"});\n"
		"</script>\n"
		"</body>\n"
		"</html>");

	AsyncWebServerResponse *response = beginHtmlResponse(request, webString, strlen(webString));
	response->addHeader("Sensor", "content");
	response->addHeader("Cache-Control", "no-cache");
	request->send(response);
}
void handle_storage(AsyncWebServerRequest *request)
{
	if (!fw::web::loggedIn(request))
	{
		return request->requestAuthentication();
	}

	fw::power::noteStandbyActivity();

	const char *dirname = "/";

	unsigned long cardTotal = LITTLEFS.totalBytes();
	unsigned long cardUsed = LITTLEFS.usedBytes();

// #ifdef NAWS4
// render:
// #endif
#ifdef LOG_FILE
	// Not by GET, so no link or image on another page can do it.
	if (request->method() == HTTP_POST && request->hasArg("ramclear"))
		fw::storage::logStore().clear();
#endif
	if (request->hasArg("delete")
#ifdef SDCARD
		|| request->hasArg("sddelete")
#endif
	)
	{
		for (uint8_t i = 0; i < request->args(); i++)
		{
			if (request->argName(i) == "FILE")
			{
				String path = request->arg(i);
#ifdef SDCARD
				if (request->hasArg("sddelete"))
				{
					if (SD.remove("/" + path))
					{
#ifdef DEBUG
						if (auto *console = fw::bus::consoleStream())
							console->println("SD File deleted: " + path);
#endif
					}
#ifdef DEBUG
					else
					{
						if (auto *console = fw::bus::consoleStream())
							console->println("SD Delete failed: " + path);
					}
#endif
					break;
				}
#endif

#ifdef DEBUG
				if (auto *console = fw::bus::consoleStream())
					console->println("Deleting file: " + path);
#endif
				const auto result = fw::web::removeStorageFile(path);
				if (fw::web::answerRefused(request, result))
					return;
				if (result == fw::web::FileResult::Ok)
				{
					// html = "File deleted";
#ifdef DEBUG
					if (auto *console = fw::bus::consoleStream())
						console->println("File deleted");
#endif
				}
				else
				{
					// html = "Delete failed";
#ifdef DEBUG
					if (auto *console = fw::bus::consoleStream())
						console->println("Delete failed");
#endif
				}
				break;
			}
		}
	}
	else if (request->hasArg("download"))
	{
		for (uint8_t i = 0; i < request->args(); i++)
		{
			if (request->argName(i) == "FILE")
			{
				String path = request->arg(i);
				String dataType = "";
				if (path.endsWith(".src"))
					path = path.substring(0, path.lastIndexOf("."));
				else if (path.endsWith(".htm"))
					dataType = "text/html";
				else if (path.endsWith(".csv"))
					dataType = "text/csv";
				else if (path.endsWith(".css"))
					dataType = "text/css";
				else if (path.endsWith(".xml"))
					dataType = "text/xml";
				else if (path.endsWith(".png"))
					dataType = "image/png";
				else if (path.endsWith(".gif"))
					dataType = "image/gif";
				else if (path.endsWith(".jpg"))
					dataType = "image/jpeg";
				else if (path.endsWith(".ico"))
					dataType = "image/x-icon";
				else if (path.endsWith(".svg"))
					dataType = "image/svg+xml";
				else if (path.endsWith(".ico"))
					dataType = "image/x-icon";
				else if (path.endsWith(".js"))
					dataType = "application/javascript";
				else if (path.endsWith(".pdf"))
					dataType = "application/pdf";
				else if (path.endsWith(".zip"))
					dataType = "application/zip";
				else if (path.endsWith(".cfg"))
					dataType = "plain/text";
				else if (path.endsWith(".json"))
					dataType = "application/json";
				else if (path.endsWith(".gz"))
				{
					if (path.startsWith("/gz/htm"))
						dataType = "text/html";
					else if (path.startsWith("/gz/css"))
						dataType = "text/css";
					else if (path.startsWith("/gz/csv"))
						dataType = "text/csv";
					else if (path.startsWith("/gz/xml"))
						dataType = "text/xml";
					else if (path.startsWith("/gz/js"))
						dataType = "application/javascript";
					else if (path.startsWith("/gz/svg"))
						dataType = "image/svg+xml";
					else
						dataType = "application/x-gzip";
				}
				else
				{
					dataType = "application/octet-stream";
					path = path.substring(0, path.lastIndexOf("."));
					// html = "File type not support";
					// request->send_P(404, PSTR("text/plain"), PSTR("File type not support"));
					// break;
				}

				if (path != "" && dataType != "")
				{
					String file = "/" + path;
					// request->send(LITTLEFS, file, dataType, true);
					AsyncWebServerResponse *response = request->beginResponse(LITTLEFS, file, dataType, true);
					// response->addHeader("Content-Disposition","attachment");
					request->send(response);
				}
				else
				{
					if (dataType != "")
						request->send_P(404, PSTR("text/plain"), PSTR("ContentType Not Support"));
					else
						request->send_P(404, PSTR("text/plain"), PSTR("File Not found"));
				}
				return;
			}
		}
	}

	// Using dynamic memory allocation instead of String
	size_t pageCapacity = 16384;
#ifdef LOG_FILE
	// Room of its own, so that the table takes no file off the list below.
	pageCapacity += fw::web::ramLogTableCapacity;
#endif
	// The list stops here to leave room for the upload form.
	const size_t listLimit = pageCapacity - 768;
	char *webString = allocateStringMemory(pageCapacity);
	if (!webString)
	{
		request->send(503, "text/html", "<h3>Device busy, please reload</h3>");
		return; // Memory allocation failed
	}

	strcat(webString, "<script type=\"text/javascript\">\n"
					  "function sub(obj){"
					  "var fileName = obj.value.split('\\\\');"
					  "document.getElementById('file-input').innerHTML = '   '+ fileName[fileName.length-1];"
					  "}\n"
					  //"var form = document.getElementById('upload_form');"
					  "$('form').submit(function(e){"
					  "e.preventDefault();"
					  "var data = new FormData(e.currentTarget);\n"

					  "if(e.currentTarget.id === 'upload_form'){ document.getElementById('upload_sumbit').disabled = true;"
					  "var formUp = $('#upload_form')[0];"
					  "var dataUp = new FormData(formUp);"
					  //"document.getElementById('upload_sumbit').disabled = true;"
					  "$.ajax({"
					  "url: '/upload',"
					  "type: 'POST',"
					  "data: dataUp,"
					  "contentType: false,"
					  "processData:false,"
					  "xhr: function() {"
					  "var xhr = new window.XMLHttpRequest();"
					  "xhr.upload.addEventListener('progress', function(evt) {"
					  "if (evt.lengthComputable) {"
					  "var per = evt.loaded / evt.total;"
					  "$('#prg').html(Math.round(per*100) + '%');"
					  "$('#bar').css('width',Math.round(per*100) + '%');"
					  "}"
					  "}, false);"
					  "return xhr;"
					  "},"
					  "success:function(d, s) {"
					  "alert(d);"
					  "loadTab(\"/storage\");\n"
					  "},"
					  "error: function (a, b, c) {"
					  "alert(a.responseText || 'Upload failed');"
					  "document.getElementById('upload_sumbit').disabled = false;"
					  "}"
					  "});"
					  //"});"
					  "}else{"
					  "$.ajax({"
					  "url: '/storage',"
					  "type: 'POST',"
					  "data: data,"
					  "contentType: false,"
					  "processData:false,"
					  "success:function(d, s) {"
					  //"alert('Upload Success');"
					  "if(e.currentTarget.id===\"formDelete\" || e.currentTarget.id===\"formSDDelete\") loadTab(\"/storage\");\n"
					  "},"
					  "error: function (a, b, c) {"
					  "alert(a.responseText || 'File operation failed');"
					  "}"
					  "});"
					  //"});"
					  "}"
					  "});"
					  "</script>");

	strcat(webString,
		"<div style=\"font-size: 8pt;text-align:left;\">"
		"<b>Total space: </b>");

	char temp_buffer[512];
	if (cardTotal > 1000000)
	{
		snprintf(temp_buffer, sizeof(temp_buffer), "%.2f MByte ,", (double)cardTotal / 1048576);
		strcat(webString, temp_buffer);
	}
	else
	{
		snprintf(temp_buffer, sizeof(temp_buffer), "%.2f KByte ,", (double)cardTotal / 1024);
		strcat(webString, temp_buffer);
	}

	strcat(webString, "<b>Used space: </b>");
	snprintf(temp_buffer, sizeof(temp_buffer), "%.2f KByte", (double)cardUsed / 1024);
	strcat(webString, temp_buffer);

	

	snprintf(temp_buffer, sizeof(temp_buffer), "</br>Listing directory: </b>%s</div>\n", dirname);
	strcat(webString, temp_buffer);
#ifdef LOG_FILE
	fw::web::appendRamLogTable(webString);
#endif

	// The list stops at the first file without room.
	const auto listFiles = [webString, listLimit](auto &directory, const fw::web::FileTable &table)
	{
		fw::web::appendTableHead(webString, listLimit, table);
		char date[40];
		for (auto file = directory.openNextFile(); file; file = directory.openNextFile())
		{
			const time_t written = file.getLastWrite();
			struct tm local;
			localtime_r(&written, &local);
			strftime(date, sizeof(date), "%Y-%m-%d %H:%M:%S", &local);
			if (!fw::web::appendFileRow(webString, listLimit, table, {file.name(), file.size(), date, file.isDirectory()}))
				break;
		}
		strcat(webString, "</table>\n");
	};

	File root = LITTLEFS.open(dirname);
	if (!root)
	{
		strcat(webString, "Failed to open directory\n");
		// return;
	}
	if (!root.isDirectory())
	{
		strcat(webString, "Not a directory");
		// return;
	}

	#ifdef SDCARD
	// ===== SD Card Section (NAWS4) =====
	strcat(webString,"<br><div style=\"font-size:8pt;text-align:left;\">");
	if (sdCardMounted && (SD.cardType() != CARD_NONE))
	{
		strcat(webString, "<b>SD Card: </b>");
		const char *sdTypeName = "UNKNOWN";
		uint8_t sdType = SD.cardType();
		if (sdType == CARD_MMC)
			sdTypeName = "MMC";
		else if (sdType == CARD_SD)
			sdTypeName = "SDSC";
		else if (sdType == CARD_SDHC)
			sdTypeName = "SDHC/SDXC";
		else if (sdType == CARD_NONE)
			sdTypeName = "NONE";
		snprintf(temp_buffer, sizeof(temp_buffer), "Type: %s, Size: %.2f MByte</div>\n", sdTypeName, (double)SD.cardSize() / 1048576.0);
		strcat(webString, temp_buffer);

		fs::File sdRoot = SD.open("/");
		if (sdRoot)
			listFiles(sdRoot, {"SD ", "#0ADD9C", "/sd", "/sddownload?FILE=", "sd", "formSD"});
		else
		{
			strcat(webString, "Failed to open SD directory</div>\n");
		}
	}
	else
	{
		strcat(webString, "<b>SD Card: </b>Not detected / Not mounted</div>\n");
	}
#endif

	listFiles(root, {"", "#03DDFC", "/", "/download?FILE=", "", "form"});

	// UPLOAD CONFIGURATION FILE
	strcat(webString, "<br><form accept-charset=\"UTF-8\" action=\"#\" "
					  "class=\"form-horizontal\" id=\"upload_form\" method=\"post\" "
					  "enctype=\"multipart/form-data\">\n");

	strcat(webString, "<table border=\"1\" style=\"margin-top:10px;width:100%;\">\n");
	strcat(webString, "<tr align=\"center\" bgcolor=\"#03DDFC\">"
					  "<th colspan=\"3\"><b>UPLOAD FILE</b></th>"
					  "</tr>\n");

	strcat(webString, "<tr align=\"center\">"
					  "<td width=\"60\" align=\"right\"><b>File:</b></td>"
					  "<td align=\"left\"><input type=\"file\" name=\"data\" required></td>"
					  "<td width=\"120\"><button class=\"button\" type='submit' id='upload_sumbit'>UPLOAD</button></td>"
					  "</tr>\n");

	strcat(webString,
		"</table>\n"
		"</form><br/>\n");

	strcat(webString, "</body>\n</html>\n");

	AsyncWebServerResponse *response = beginHtmlResponse(request, webString, strlen(webString));
	response->addHeader("Sensor", "content");
	response->addHeader("Cache-Control", "no-cache");
	request->send(response);
}

void handle_download(AsyncWebServerRequest *request)
{
	if (!fw::web::loggedIn(request))
	{
		return request->requestAuthentication();
	}
#ifdef SDCARD
	// Download file from SD Card: /sddownload?FILE=name
	if (request->hasArg("sddownload"))
	{
		if (sdCardMounted)
		{
			String sdPath = "/" + request->arg("FILE");
			if (SD.exists(sdPath))
			{
				request->send(SD, sdPath, String(), true);
				return;
			}
		}
		request->send_P(404, PSTR("text/plain"), PSTR("SD File Not found"));
		return;
	}
#endif
	String dataType = "";
	String path = "";

	if (request->args() > 0)
	{
		for (uint8_t i = 0; i < request->args(); i++)
		{
			if (request->argName(i) == "FILE")
			{
				path = request->arg(i);
				break;
			}
		}
	}

	if (path.endsWith(".src"))
		path = path.substring(0, path.lastIndexOf("."));
	else if (path.endsWith(".htm"))
		dataType = "text/html";
	else if (path.endsWith(".csv"))
		dataType = "text/csv";
	else if (path.endsWith(".css"))
		dataType = "text/css";
	else if (path.endsWith(".xml"))
		dataType = "text/xml";
	else if (path.endsWith(".png"))
		dataType = "image/png";
	else if (path.endsWith(".gif"))
		dataType = "image/gif";
	else if (path.endsWith(".jpg"))
		dataType = "image/jpeg";
	else if (path.endsWith(".ico"))
		dataType = "image/x-icon";
	else if (path.endsWith(".svg"))
		dataType = "image/svg+xml";
	else if (path.endsWith(".ico"))
		dataType = "image/x-icon";
	else if (path.endsWith(".js"))
		dataType = "application/javascript";
	else if (path.endsWith(".pdf"))
		dataType = "application/pdf";
	else if (path.endsWith(".zip"))
		dataType = "application/zip";
	else if (path.endsWith(".cfg"))
		dataType = "text/html";
	else if (path.endsWith(".json"))
		dataType = "application/json";
	else if (path.endsWith(".gz"))
	{
		if (path.startsWith("/gz/htm"))
			dataType = "text/html";
		else if (path.startsWith("/gz/css"))
			dataType = "text/css";
		else if (path.startsWith("/gz/csv"))
			dataType = "text/csv";
		else if (path.startsWith("/gz/xml"))
			dataType = "text/xml";
		else if (path.startsWith("/gz/js"))
			dataType = "application/javascript";
		else if (path.startsWith("/gz/svg"))
			dataType = "image/svg+xml";
		else
			dataType = "application/x-gzip";
	}

	if (path != "" && dataType != "")
	{
		String file = "/" + path;
		request->send(LITTLEFS, file, dataType, true);
		// AsyncWebServerResponse *response = request->beginResponse(LITTLEFS, file, dataType, true);
		// response->addHeader("Content-Disposition","attachment");
		// request->send(response);
	}
	else
	{
		if (dataType != "")
			request->send_P(404, PSTR("text/plain"), PSTR("ContentType Not Support"));
		else
			request->send_P(404, PSTR("text/plain"), PSTR("File Not found"));
	}
}

void handle_delete(AsyncWebServerRequest *request)
{
	if (!fw::web::loggedIn(request))
	{
		return request->requestAuthentication();
	}
	String html = "FAIL";
	String dataType = "text/plain";
	String path;
	if (request->args() > 0)
	{
		for (uint8_t i = 0; i < request->args(); i++)
		{
			if (request->argName(i) == "FILE")
			{
				path = request->arg(i);
#ifdef DEBUG
				if (auto *console = fw::bus::consoleStream())
					console->println("Deleting file: " + path);
#endif
				const auto result = fw::web::removeStorageFile(path);
				if (fw::web::answerRefused(request, result))
					return;
				if (result == fw::web::FileResult::Ok)
				{
					html = "File deleted";
#ifdef DEBUG
					if (auto *console = fw::bus::consoleStream())
						console->println("File deleted");
#endif
				}
				else
				{
					html = "Delete failed";
#ifdef DEBUG
					if (auto *console = fw::bus::consoleStream())
						console->println("Delete failed");
#endif
				}
				break;
			}
		}
	}
	request->send(200, "text/html", html); // send to someones browser when asked
}

void handle_format(AsyncWebServerRequest *request)
{
	if (!fw::web::loggedIn(request))
	{
		return request->requestAuthentication();
	}
	String html = "FAIL";
	if (request->args() > 0)
	{
		for (uint8_t i = 0; i < request->args(); i++)
		{
			if (request->argName(i) == "commit")
			{
				if (request->arg(i) == "FORMAT")
				{
					const auto result = fw::web::formatStorage();
					if (fw::web::answerRefused(request, result))
						return;
					if (result == fw::web::FileResult::Ok)
						html = "OK";
					break;
				}
			}
		}
	}

	request->send(200, "text/html", html); // send to someones browser when asked
}

static fw::web::RealtimeMailbox realtimeInbox;

// The modem of the radio that has received the packet.
static bool isLora(const rfRxInfoType &rf)
{
#ifdef RF2
	if (rf.rfch == 2)
		return config.rf1.mode == RF_MODE_LoRa;
#endif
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
		json.reset();
		return;
	}
	constexpr size_t capacity = fw::web::realtimeCapacity(fw::aprs::tnc2Capacity);
	if (!json)
		json.reset(new (std::nothrow) char[capacity]);
	if (!json)
		return;

	const size_t length = fw::web::formatRealtime(json.get(), capacity, tnc2.c_str(), tnc2.length(),
	                                             rf, isLora(rf), active, time(nullptr));
	if (length)
		fw::web::showLive(fw::web::Live::Packet, json.get(), length);
}

// ---------------------------------------------------------------------------
// Minimal HTTP/1.1 GET client (plain http:// only).
// Replaces HTTPClient, which always links NetworkClientSecure + mbedTLS
// (~13KB of flash) even though the OTA/version endpoints are plain HTTP.
// ---------------------------------------------------------------------------
struct HttpGetClient
{
	WiFiClient client;
	int status = -1;
	long contentLength = -1;
	bool chunked = false;

	bool begin(const char *url, uint32_t timeoutMs = 10000)
	{
		if (url == NULL || strncmp(url, "http://", 7) != 0)
			return false;
		const char *hostStart = url + 7;
		const char *slash = strchr(hostStart, '/');
		size_t hostLen = slash ? (size_t)(slash - hostStart) : strlen(hostStart);
		if (hostLen == 0 || hostLen >= 128)
			return false;

		char hostPort[128];
		memcpy(hostPort, hostStart, hostLen);
		hostPort[hostLen] = '\0';
		const char *path = slash ? slash : "/";

		char host[128];
		strcpy(host, hostPort);
		uint16_t port = 80;
		char *colon = strchr(host, ':');
		if (colon != NULL)
		{
			*colon = '\0';
			port = (uint16_t)atoi(colon + 1);
		}

		client.setTimeout(timeoutMs);
		if (!client.connect(host, port, (int32_t)timeoutMs))
			return false;

		client.printf("GET %s HTTP/1.1\r\nHost: %s\r\nUser-Agent: ESP32APRS_LoRa\r\nConnection: close\r\n\r\n", path, hostPort);

		String line = client.readStringUntil('\n');
		if (!line.startsWith("HTTP/"))
			return false;
		int sp = line.indexOf(' ');
		status = (sp > 0) ? line.substring(sp + 1).toInt() : -1;

		String lc;
		while (client.connected() || client.available())
		{
			line = client.readStringUntil('\n');
			if (line.length() == 0 || line == "\r")
				break;
			line.trim();
			lc = line;
			lc.toLowerCase();
			if (lc.startsWith("content-length:"))
				contentLength = lc.substring(15).toInt();
			else if (lc.startsWith("transfer-encoding:") && lc.indexOf("chunked") >= 0)
				chunked = true;
		}
		return true;
	}

	// Reads the next piece of the response body. Returns bytes read, 0 at end.
	int readBody(uint8_t *buf, size_t len)
	{
		if (!chunked)
		{
			if (contentLength >= 0)
			{
				if (bufRead >= contentLength)
					return 0;
				long left = contentLength - bufRead;
				if ((long)len > left)
					len = (size_t)left;
			}
			int n = client.readBytes(buf, len);
			if (n <= 0)
				return 0;
			bufRead += n;
			return n;
		}

		if (chunkRemaining == 0)
		{
			client.readStringUntil('\n'); // CRLF that ends the previous chunk
			chunkRemaining = -1;
		}
		if (chunkRemaining < 0)
		{
			String sz = client.readStringUntil('\n');
			sz.trim();
			if (sz.length() == 0)
				return 0;
			chunkRemaining = strtol(sz.c_str(), NULL, 16);
			if (chunkRemaining <= 0)
				return 0;
		}
		if ((long)len > chunkRemaining)
			len = (size_t)chunkRemaining;
		int n = client.readBytes(buf, len);
		if (n <= 0)
			return 0;
		chunkRemaining -= n;
		return n;
	}

	String readAll(size_t maxLen = 8192)
	{
		String out;
		uint8_t buf[128];
		int n;
		while (out.length() < maxLen && (n = readBody(buf, sizeof(buf))) > 0)
			out.concat((const char *)buf, n);
		return out;
	}

	void end() { client.stop(); }

private:
	long bufRead = 0;
	long chunkRemaining = -1;
};

// handle_ota_url() has called beginUpdate().
static void ota_url_task(void *pvParameters)
{
	char *url = (char *)pvParameters;
	HttpGetClient http;
	if (http.begin(url, 30000) && http.status == 200)
	{
		bool started = (http.contentLength > 0) ? Update.begin(http.contentLength) : Update.begin(UPDATE_SIZE_UNKNOWN);
		if (started)
		{
			if (http.chunked)
			{
				uint8_t buf[512];
				int n;
				while ((n = http.readBody(buf, sizeof(buf))) > 0)
				{
					if (Update.write(buf, n) != (size_t)n)
						break;
				}
			}
			else
			{
				Update.writeStream(http.client);
			}
			if (Update.end(true))
			{
				log_i("OTA URL update success, rebooting");
				systemRestart("OTA URL update complete");
			}
			else
			{
				if (auto *console = fw::bus::consoleStream())
					Update.printError(*console);
			}
		}
		else
		{
			log_e("OTA URL: Update.begin failed");
		}
	}
	else
	{
		log_e("OTA URL: HTTP GET failed, code=%d", http.status);
	}
	http.end();
	free(url);
	fw::endUpdate();
	vTaskDelete(NULL);
}

void handle_ota_url(AsyncWebServerRequest *request)
{
	if (!fw::web::loggedIn(request)) {
		return request->requestAuthentication();
	}
	if (!request->hasParam("url", true)) {
		request->send(400, "text/plain", "Missing url parameter");
		return;
	}
	String urlStr = request->getParam("url", true)->value();
	if (urlStr.length() == 0) {
		request->send(400, "text/plain", "Empty url");
		return;
	}
	// The lightweight HTTP client used here supports plain http:// only
	// (HTTPS would require the mbedTLS stack removed to save flash).
	if (!urlStr.startsWith("http://")) {
		request->send(400, "text/plain", "Only http:// URLs are supported");
		return;
	}
	char *urlBuf = (char *)malloc(urlStr.length() + 1);
	if (!urlBuf) {
		request->send(500, "text/plain", "Out of memory");
		return;
	}
	strcpy(urlBuf, urlStr.c_str());
	const fw::UpdateStart start = fw::beginUpdate();
	if (start != fw::UpdateStart::Ok) {
		free(urlBuf);
		return request->send(409, "text/plain", fw::reasonOf(start));
	}
	if (xTaskCreate(ota_url_task, "ota_url_task", 8192, urlBuf, 5, NULL) != pdPASS) {
		fw::endUpdate();
		free(urlBuf);
		return request->send(500, "text/plain", "Out of memory");
	}
	request->send(200, "text/plain", "OTA update started");
}

// Remote version file published by copy_firmware.py, checked against the
// running VERSION/VERSION_BUILD to let the "about" page report new releases.
#define VERSION_CHECK_URL "http://fw.nakhonthai.net/LoRa/version.json"

void handle_check_version(AsyncWebServerRequest *request)
{
	if (!fw::web::loggedIn(request))
	{
		return request->requestAuthentication();
	}

	HttpGetClient http;
	if (!http.begin(VERSION_CHECK_URL, 5000) || http.status != 200)
	{
		int httpCode = http.status;
		http.end();
		char errBuf[100];
		snprintf(errBuf, sizeof(errBuf), "{\"error\":\"HTTP GET failed, code=%d\"}", httpCode);
		request->send(500, "application/json", errBuf);
		return;
	}

	String payload = http.readAll();
	http.end();

	JsonDocument doc;
	DeserializationError err = deserializeJson(doc, payload);
	if (err)
	{
		request->send(500, "application/json", "{\"error\":\"Invalid version data\"}");
		return;
	}

	const char *latestVersion = doc["version"] | "";
	const char *latestBuild = doc["build"] | "";
	const char *latestDate = doc["date"] | "";

	bool updateAvailable = (strcmp(latestVersion, VERSION) != 0) || (strcmp(latestBuild, VERSION_BUILD) != 0);

	char resp[400];
	snprintf(resp, sizeof(resp),
			 "{\"current_version\":\"%s\",\"current_build\":\"%s\",\"latest_version\":\"%s\",\"latest_build\":\"%s\",\"latest_date\":\"%s\",\"update_available\":%s}",
			 VERSION, VERSION_BUILD, latestVersion, latestBuild, latestDate, updateAvailable ? "true" : "false");
	request->send(200, "application/json", resp);
}

void handle_about(AsyncWebServerRequest *request)
{
	if (!fw::web::loggedIn(request))
	{
		return request->requestAuthentication();
	}
	char FirmwareOTA[50];
	char strCID[50];
	uint64_t chipid = ESP.getEfuseMac();
	sprintf(strCID, "%04X%08X", (uint16_t)(chipid >> 32), (uint32_t)chipid);

	// Allocate memory for HTML content
	char *webString = allocateStringMemory(16384); // Start with 16KB buffer
	if (!webString)
	{
		request->send(503, "text/html", "<h3>Device busy, please reload</h3>");
		return;
	}
	strcpy(webString, "<table style=\"text-align:unset;border-width:0px;background:unset\"><tr style=\"background:unset;\"><td width=\"49%\" style=\"border:unset;\">");

	strcat(webString,
		"<table>"
		"<th colspan=\"2\"><span><b>System Information</b></span></th>\n");
	// strcat(webString, "<tr><th width=\"200\"><span><b>Name</b></span></th><th><span><b>Information</b></span></th></tr>";
	strcat(webString, "<tr><td align=\"right\"><b>Hardware Version: </b></td><td align=\"left\">");

	// Build a dot-free version string for use in firmware filenames
	char verNoDot[20];
	{
		const char *src = VERSION;
		char *dst = verNoDot;
		while (*src) { if (*src != '.') *dst++ = *src; src++; }
		*dst = '\0';
	}
	char ver[20];
	sprintf(ver, "V%s%s.bin", verNoDot, VERSION_BUILD);
#ifdef HT_CT62
	strcat(webString, "HT-CT62,ESP32-C3 DIY");
	sprintf(FirmwareOTA, "HTCT62_%s", ver);
#elif LORA_TRACKER
	strcat(webString, "APRS LoRa Tracker Rev.1");
	sprintf(FirmwareOTA, "LoRaTracker_%s", ver);
#elif ESP32C3_MINI
	strcat(webString, "ESP32-C3-Mini,ESP32-C3 DIY");
	sprintf(FirmwareOTA, "ESP32C3mini_%s", ver);
#elif defined(TTGO_LORA32_V1)
	strcat(webString, "TTGO LORA32 V1,ESP32 DIY");
	sprintf(FirmwareOTA, "TTGO_LoRa32V1_%s", ver);
#elif defined(TTGO_LORA32_V1_6)
	strcat(webString, "TTGO LORA32(T3) V1.6,ESP32 DIY");
	sprintf(FirmwareOTA, "TTGO_LoRa32_V16_%s", ver);
#elif defined(TTGO_T_Beam_V1_2)
	strcat(webString, "TTGO_T_Beam_V1.2,ESP32 DIY");
	sprintf(FirmwareOTA, "TTGO_TBeam_V12_%s", ver);
#elif defined(TTGO_LORA32_V21)
	strcat(webString, "TTGO_T_LORA32_V2.1-GPS,ESP32 DIY");
	sprintf(FirmwareOTA, "TTGO_LoRa32_V21_%s", ver);
#elif defined(T_BEAM_S3_SUPREME)
	strcat(webString, "T_BEAM_S3_SUPREME");
	sprintf(FirmwareOTA, "TBEAM_S3_SUPREME_%s", ver);
#elif defined(T_BEAM_S3_BPF)
	strcat(webString, "LilyGo T-Beam-BPF");
	sprintf(FirmwareOTA, "TBEAM_S3_BPF_%s", ver);
#elif defined(T_BEAM_S3_1W)
	strcat(webString, "LilyGo T-Beam-1W");
	sprintf(FirmwareOTA, "TBEAM_S3_1W_%s", ver);
#elif defined(HELTEC_HTIT_TRACKER)
	strcat(webString, "HELTEC HTIT-TRACKER,ESP32-S3 DIY");
	sprintf(FirmwareOTA, "HTITTracker_%s", ver);
#elif defined(HELTEC_V3_GPS)
	strcat(webString, "HELTEC WiFi LoRa32 V3,ESP32-S3 DIY");
	sprintf(FirmwareOTA, "HELTEC_LoRa32_V3_%s", ver);
#elif defined(APRS_LORA_HT)
	strcat(webString, "APRS LoRa HT,ESP32-S3 DIY");
	sprintf(FirmwareOTA, "LoRaHT_%s", ver);
#elif defined(NAWS4)
	strcat(webString, "NAWS4,ESP32-S3 DIY");
	sprintf(FirmwareOTA, "NAWS4_%s", ver);
#elif defined(APRS_LORA_DONGLE)
	strcat(webString, "APRS LoRa Dongle,ESP32-S3 DIY");
	sprintf(FirmwareOTA, "LoRaDongle_V%s%s.bin", verNoDot, VERSION_BUILD);
#elif defined(TTGO_T_Beam_V1_2_SX1262) || defined(TTGO_T_Beam_V1_2_SX1268)
	strcat(webString, "TTGO_T_Beam_V1_2_SX1262,TTGO_T_Beam_V1_2_SX1268");
#elif defined(BV5DJ_BOARD)
	strcat(webString, "BV5DJ BOARD");
#else
	strcat(webString, "UNKNOW BOARD");
#endif
	strcat(webString, "</td></tr>");

	char *temp_str = allocateStringMemory(512);
	if (temp_str)
	{
		snprintf(temp_str, 512, "<tr><td align=\"right\"><b>Firmware Version: </b></td><td align=\"left\"> V%s%s</td></tr>\n", VERSION, VERSION_BUILD);
		strcat(webString, temp_str);

		snprintf(temp_str, 512, "<tr><td align=\"right\"><b>RF Module: </b></td><td align=\"left\"> %s</td></tr>\n", RF_TYPE[config.rf.type]);
		strcat(webString, temp_str);

		snprintf(temp_str, 512, "<tr><td align=\"right\"><b>ESP32 Model: </b></td><td align=\"left\"> %s</td></tr>", ESP.getChipModel());
		strcat(webString, temp_str);

		snprintf(temp_str, 512, "<tr><td align=\"right\"><b>Revision: </b></td><td align=\"left\"> %d</td></tr>", ESP.getChipRevision());
		strcat(webString, temp_str);

		snprintf(temp_str, 512, "<tr><td align=\"right\"><b>Chip ID: </b></td><td align=\"left\"> %s</td></tr>", strCID);
		strcat(webString, temp_str);

		snprintf(temp_str, 512, "<tr><td align=\"right\"><b>Flash: </b></td><td align=\"left\">%d KByte</td></tr>", ESP.getFlashChipSize() / 1024);
		strcat(webString, temp_str);

		snprintf(temp_str, 512, "<tr><td align=\"right\"><b>PSRAM: </b></td><td align=\"left\">%.1f/%.1f KByte</td></tr>",
				 (float)ESP.getFreePsram() / 1024, (float)ESP.getPsramSize() / 1024);
		strcat(webString, temp_str);

		snprintf(temp_str, 512, "<tr><td align=\"right\"><b>FILE SYSTEM: </b></td><td align=\"left\">%.1f/%.1f KByte</td></tr>",
				 (float)LITTLEFS.usedBytes() / 1024, (float)LITTLEFS.totalBytes() / 1024);
		strcat(webString, temp_str);

		free(temp_str);
	}

	strcat(webString,
		"</table>"
		"</td><td width=\"2%\" style=\"border:unset;\"></td>"
		"<td width=\"49%\" style=\"border:unset;\">");

	strcat(webString,
		"<table>"
		"<th colspan=\"2\"><span><b>Developer/Support Information</b></span></th>\n"
		"<tr><td align=\"right\"><b>Author: </b></td><td align=\"left\">Mr.Somkiat Nakhonthai </td></tr>"
		"<tr><td align=\"right\"><b>Callsign: </b></td><td align=\"left\">HS5TQA,Atten,Nakhonthai</td></tr>\n"
		"<tr><td align=\"right\"><b>Country: </b></td><td align=\"left\">Bangkok,Thailand</td></tr>\n"
		"<tr><td align=\"right\"><b>Github: </b></td><td align=\"left\"><a href=\"https://github.com/nakhonthai\" target=\"_github\">https://github.com/nakhonthai</a></td></tr>"
		"<tr><td align=\"right\"><b>Youtube: </b></td><td align=\"left\"><a href=\"https://www.youtube.com/@HS5TQA\" target=\"_youtube\">https://www.youtube.com/@HS5TQA</a></td></tr>"
		"<tr><td align=\"right\"><b>Facebook: </b></td><td align=\"left\"><a href=\"https://www.facebook.com/atten\" target=\"_facebook\">https://www.facebook.com/atten</a></td></tr>"
		"<tr><td align=\"right\"><b>Chat: </b></td><td align=\"left\">Telegram:<a href=\"https://t.me/HS5TQA\" target=\"_line\">@HS5TQA</a> , WeChat:HS5TQA</td></tr>"
		"<tr><td align=\"right\"><b>Sponsors: </b></td><td align=\"left\"><a href=\"https://github.com/sponsors/nakhonthai\" target=\"_sponsor\">https://github.com/sponsors/nakhonthai</a></td></tr>"
		"<tr><td align=\"right\"><b>Donate: </b></td><td align=\"left\"><a href=\"https://www.paypal.me/0hs5tqa0\" target=\"_sponsor\">https://www.paypal.me/0hs5tqa0</a></td></tr>");

	strcat(webString,
		"</table>"
		"</td></tr></table><br />");

	strcat(webString, "<table style=\"text-align:unset;border-width:0px;background:unset\"><tr style=\"background:unset;\"><td width=\"49%\" style=\"border:unset;\">");

	strcat(webString,
		"<table>\n"
		"<th colspan=\"2\"><span><b>WiFi Status</b></span></th>\n"
		"<tr><td align=\"right\"><b>Mode:</b></td>\n"
		"<td align=\"left\">");
	uint8_t wifiMode = wifiModeEffective();
	if (wifiMode == WIFI_AP_FIX)
	{
		strcat(webString, "AP");
	}
	else if (wifiMode == WIFI_STA_FIX)
	{
		strcat(webString, "STA");
	}
	else if (wifiMode == WIFI_AP_STA_FIX)
	{
		strcat(webString, "AP+STA");
	}
	else
	{
		strcat(webString, "OFF");
	}
	uint8_t proto = 0;
	esp_wifi_get_protocol(WIFI_IF_STA, &proto);
	strcat(webString, " (802.11");
	if (proto & WIFI_PROTOCOL_11B)
		strcat(webString, "b");
	if (proto & WIFI_PROTOCOL_11G)
		strcat(webString, "g");
	if (proto & WIFI_PROTOCOL_11N)
		strcat(webString, "n");
	if (proto & WIFI_PROTOCOL_LR)
		strcat(webString, "lr");
	strcat(webString, ")");

	wifi_power_t wpr = WiFi.getTxPower();
	char wifipower[20] = "";
	if (wpr < 8)
	{
		strcpy(wifipower, "-1 dBm");
	}
	else if (wpr < 21)
	{
		strcpy(wifipower, "2 dBm");
	}
	else if (wpr < 29)
	{
		strcpy(wifipower, "5 dBm");
	}
	else if (wpr < 35)
	{
		strcpy(wifipower, "8.5 dBm");
	}
	else if (wpr < 45)
	{
		strcpy(wifipower, "11 dBm");
	}
	else if (wpr < 53)
	{
		strcpy(wifipower, "13 dBm");
	}
	else if (wpr < 61)
	{
		strcpy(wifipower, "15 dBm");
	}
	else if (wpr < 69)
	{
		strcpy(wifipower, "17 dBm");
	}
	else if (wpr < 75)
	{
		strcpy(wifipower, "18.5 dBm");
	}
	else if (wpr < 77)
	{
		strcpy(wifipower, "19 dBm");
	}
	else if (wpr < 80)
	{
		strcpy(wifipower, "19.5 dBm");
	}
	else
	{
		strcpy(wifipower, "20 dBm");
	}

	strcat(webString, "</td></tr>\n");

	char *temp_str1 = allocateStringMemory(512);
	if (temp_str1)
	{
		snprintf(temp_str1, 512, "<tr><td align=\"right\" width=\"30%%\"><b>MAC:</b></td>\n<td align=\"left\">%s</td></tr>\n", WiFi.macAddress().c_str());
		strcat(webString, temp_str1);
		snprintf(temp_str1, 512, "<tr><td align=\"right\"><b>Channel:</b></td>\n<td align=\"left\">%d</td></tr>\n", WiFi.channel());
		strcat(webString, temp_str1);

		snprintf(temp_str1, 512, "<tr><td align=\"right\"><b>TX Power:</b></td>\n<td align=\"left\">%s</td></tr>\n", wifipower);
		strcat(webString, temp_str1);

		snprintf(temp_str1, 512, "<tr><td align=\"right\"><b>SSID:</b></td>\n<td align=\"left\">%s</td></tr>\n", fw::web::escaped<32>(WiFi.SSID().c_str()).text);
		strcat(webString, temp_str1);

		snprintf(temp_str1, 512, "<tr><td align=\"right\"><b>Local IP:</b></td>\n<td align=\"left\">%s</td></tr>\n", WiFi.localIP().toString().c_str());
		strcat(webString, temp_str1);

		snprintf(temp_str1, 512, "<tr><td align=\"right\"><b>Gateway IP:</b></td>\n<td align=\"left\">%s</td></tr>\n", WiFi.gatewayIP().toString().c_str());
		strcat(webString, temp_str1);
		snprintf(temp_str1, 512, "<tr><td align=\"right\"><b>DNS:</b></td>\n<td align=\"left\">%s</td></tr>\n", WiFi.dnsIP().toString().c_str());
		strcat(webString, temp_str1);

		free(temp_str1);
	}

	strcat(webString, "</table>\n");

	strcat(webString,
		"</td><td width=\"2%\" style=\"border:unset;\"></td>"
		"<td width=\"49%\" style=\"border:unset;\">"
		"<table>\n");
#ifdef PPPOS
	strcat(webString, "<th colspan=\"2\"><span><b>PPPoS Status</b></span></th>\n");

	char *temp_str2 = allocateStringMemory(512);
	if (temp_str2)
	{
		snprintf(temp_str2, 512, "<tr><td align=\"right\" width=\"30%%\"><b>Manufacturer:</b></td>\n<td align=\"left\">%s</td></tr>\n", pppStatus.manufacturer);
		strcat(webString, temp_str2);

		snprintf(temp_str2, 512, "<tr><td align=\"right\"><b>Model:</b></td>\n<td align=\"left\">%s</td></tr>\n", pppStatus.model);
		strcat(webString, temp_str2);

		snprintf(temp_str2, 512, "<tr><td align=\"right\"><b>IMEI:</b></td>\n<td align=\"left\">%s</td></tr>\n", pppStatus.imei);
		strcat(webString, temp_str2);
		snprintf(temp_str2, 512, "<tr><td align=\"right\"><b>IMSI:</b></td>\n<td align=\"left\">%s</td></tr>\n", pppStatus.imsi);
		strcat(webString, temp_str2);

		// The mobile network sends this name.
		char oper[sizeof(pppStatus.oper) * 5];
		fw::web::escapeHtml(pppStatus.oper, sizeof(pppStatus.oper), oper, sizeof(oper));
		snprintf(temp_str2, 512, "<tr><td align=\"right\"><b>Operator:</b></td>\n<td align=\"left\">%s</td></tr>\n", oper);
		strcat(webString, temp_str2);

		if (pppStatus.rssi <= -127)
			snprintf(temp_str2, 512, "<tr><td align=\"right\"><b>RSSI:</b></td>\n<td align=\"left\">N/A</td></tr>\n");
		else
			snprintf(temp_str2, 512, "<tr><td align=\"right\"><b>RSSI:</b></td>\n<td align=\"left\">%d dBm</td></tr>\n", pppStatus.rssi);
		strcat(webString, temp_str2);

		snprintf(temp_str2, 512, "<tr><td align=\"right\"><b>IP:</b></td>\n<td align=\"left\">%s</td></tr>\n", IPAddress(pppStatus.ip).toString().c_str());
		strcat(webString, temp_str2);

		snprintf(temp_str2, 512, "<tr><td align=\"right\"><b>Gateway:</b></td>\n<td align=\"left\">%s</td></tr>\n", IPAddress(pppStatus.gateway).toString().c_str());
		strcat(webString, temp_str2);
		free(temp_str2);
	}

// strcat(webString, "<tr><td align=\"right\"><b>DNS:</b></td>\n");
// strcat(webString, "<td align=\"left\">%s</td></tr>\n", IPAddress(pppStatus.dns).toString().c_str());
#endif
	strcat(webString,
		"</table>\n"
		"</td></tr></table><br />");

// strcat(webString, "<table style=\"text-align:unset;border-width:0px;background:unset\"><tr style=\"background:unset;\"><td width=\"96%\" style=\"border:unset;\">");
#ifndef NO_OTA
	strcat(webString,
		"<form method='POST' action='#' enctype='multipart/form-data' id='upload_form' class=\"form-horizontal\">\n"
		"<table>"
		"<th colspan=\"2\"><span><b>Manual Firmware Update</b></span></th>\n"
		"<tr><td align=\"right\"><b>File:</b></td><td align=\"left\"><input id=\"file\" name=\"update\" type=\"file\" onchange='sub(this)' /></td></tr>\n"
		"<tr><td align=\"right\"><b>Progress:</b></td><td><div id='prgbar'><div id='bar' style=\"width: 0px;\"><label id='prg'></label></div></div></td></tr>\n"
		"<tr><td align=\"right\"><b>Support Firmware:</b></td><td align=\"left\"><a target=\"_download\" href=\"https://github.com/nakhonthai/ESP32APRS_LoRa/releases\">https://github.com/nakhonthai/ESP32APRS_LoRa/releases</a></td></tr>\n");
	
	strcat(webString,
		"<tr><td colspan=\"2\" align=\"right\"><div class=\"col-sm-3 col-xs-4\"><input type='submit' class=\"btn btn-danger\" id=\"update_sumbit\" value='Firmware UpLoad'></div></td></tr>\n"
		"</table><br />\n"
		"</form>\n");
	// strcat(webString, "</td></tr></table><br />");

	strcat(webString, "<script>"
					  "function sub(obj){"
					  "var fileName = obj.value.split('\\\\');"
					  "document.getElementById('file-input').innerHTML = '   '+ fileName[fileName.length-1];"
					  "};"
					  "$('form').submit(function(e){"
					  "e.preventDefault();"
					  "var form = $('#upload_form')[0];"
					  "var data = new FormData(form);"
					  "document.getElementById('update_sumbit').disabled = true;"
					  "$.ajax({"
					  "url: '/update',"
					  "type: 'POST',"
					  "data: data,"
					  "contentType: false,"
					  "processData:false,"
					  "xhr: function() {"
					  "var xhr = new window.XMLHttpRequest();"
					  "xhr.upload.addEventListener('progress', function(evt) {"
					  "if (evt.lengthComputable) {"
					  "var per = evt.loaded / evt.total;"
					  "$('#prg').html(Math.round(per*100) + '%');"
					  "$('#bar').css('width',Math.round(per*100) + '%');"
					  "}"
					  "}, false);"
					  "return xhr;"
					  "},"
					  "success:function(d, s) {"
					  "alert('Wait for system reboot 10sec');"
					  "},"
					  "error: function (a, b, c) {"
					  "alert(a.responseText || 'Update failed');"
					  "document.getElementById('update_sumbit').disabled = false;"
					  "}"
					  "});"
					  "});"
					  "</script>");

	{
		char ota_url_buf[200];
		snprintf(ota_url_buf, sizeof(ota_url_buf), "http://fw.nakhonthai.net/LoRa/%s", FirmwareOTA);

		// Derive the board-specific firmware name prefix (FirmwareOTA minus the
		// trailing "_V<ver><build>.bin") so the client JS can rebuild the filename
		// for a newer release once /check_version reports one is available.
		char FirmwarePrefix[50] = "";
		{
			char suffix[40];
			snprintf(suffix, sizeof(suffix), "_V%s%s.bin", verNoDot, VERSION_BUILD);
			size_t suffixLen = strlen(suffix);
			size_t fwLen = strlen(FirmwareOTA);
			if (fwLen > suffixLen)
			{
				size_t prefixLen = fwLen - suffixLen;
				if (prefixLen >= sizeof(FirmwarePrefix))
					prefixLen = sizeof(FirmwarePrefix) - 1;
				memcpy(FirmwarePrefix, FirmwareOTA, prefixLen);
				FirmwarePrefix[prefixLen] = '\0';
			}
		}

		strcat(webString,
		"<table>"
		"<th colspan=\"2\"><span><b>OTA Online Firmware Update</b></span></th>\n");
		char ota_row[512];
		snprintf(ota_row, sizeof(ota_row),
			"<tr><td align=\"right\"><b>Firmware File:</b></td><td align=\"left\"><a id=\"fw_file_link\" href=\"%s\" target=\"_blank\">%s</a></td></tr>\n",
			ota_url_buf, FirmwareOTA);
		strcat(webString, ota_row);
		snprintf(ota_row, sizeof(ota_row),
			"<tr><td align=\"right\"><b>Current Version:</b></td><td align=\"left\">V%s%s</td></tr>\n",
			VERSION, VERSION_BUILD);
		strcat(webString, ota_row);
		strcat(webString, "<tr><td align=\"right\"><b>Status:</b></td><td><span id='ota_prg'>Ready</span></td></tr>\n");
		snprintf(ota_row, sizeof(ota_row),
			"<tr><td colspan=\"2\" align=\"right\"><div class=\"col-sm-3 col-xs-4\">"
			"<input type='hidden' id='ota_url' value='%s'>"
			"<input type='hidden' id='fw_prefix' value='%s'>"
			"<input type='button' class=\"btn btn-danger\" id=\"check_ver_btn\" value='Check New Version'>"
			"<input type='button' class=\"btn btn-danger\" id=\"ota_sumbit\" value='Firmware Update'>"
			"</div></td></tr>\n",
			ota_url_buf, FirmwarePrefix);
		strcat(webString, ota_row);
		strcat(webString, "</table><br />\n");
	}

	// strcat(webString, "<table>");
	// strcat(webString, "<th colspan=\"2\"><span><b>Check for New Version</b></span></th>\n");
	// strcat(webString, "<tr><td align=\"right\"><b>Update Server:</b></td><td align=\"left\"><a href=\"" VERSION_CHECK_URL "\" target=\"_blank\">" VERSION_CHECK_URL "</a></td></tr>\n");
	// strcat(webString, "<tr><td align=\"right\"><b>Status:</b></td><td align=\"left\"><span id='ver_check_result'>-</span></td></tr>\n");
	// strcat(webString, "<tr><td colspan=\"2\" align=\"right\"><div class=\"col-sm-3 col-xs-4\"><input type='button' class=\"btn btn-danger\" id=\"check_ver_btn\" value='Check New Version'></div></td></tr>\n");
	// strcat(webString, "</table><br />\n");

	strcat(webString, "<script>"
					  "document.getElementById('check_ver_btn').addEventListener('click', function(){"
					  "document.getElementById('check_ver_btn').disabled = true;"
					  "document.getElementById('ota_prg').innerHTML = 'Checking...';"
					  "$.ajax({"
					  "url: '/check_version',"
					  "type: 'GET',"
					  "dataType: 'json',"
					  "success: function(d) {"
					  "document.getElementById('check_ver_btn').disabled = false;"
					  "if (d.update_available) {"
					  "var noDotVer = d.latest_version.replace(/\\./g, '');"
					  "var prefix = document.getElementById('fw_prefix').value;"
					  "var newFile = prefix + '_V' + noDotVer + d.latest_build + '.bin';"
					  "var newUrl = 'http://fw.nakhonthai.net/LoRa/' + newFile;"
					  "var fwLink = document.getElementById('fw_file_link');"
					  "fwLink.href = newUrl;"
					  "fwLink.textContent = newFile;"
					  "document.getElementById('ota_url').value = newUrl;"
					  "document.getElementById('ota_prg').textContent = 'New version available: V' + d.latest_version + d.latest_build + ' (' + d.latest_date + ') - firmware link updated.';"
					  "} else {"
					  "document.getElementById('ota_prg').innerHTML = 'You are using the latest version.';"
					  "}"
					  "},"
					  "error: function(a, b, c) {"
					  "document.getElementById('check_ver_btn').disabled = false;"
					  "document.getElementById('ota_prg').innerHTML = 'Error checking version: ' + c;"
					  "}"
					  "});"
					  "});"
					  "</script>");

	strcat(webString, "<script>"
					  "document.getElementById('ota_sumbit').addEventListener('click', function(){"
					  "if (!confirm('Download and install firmware from URL?\\n' + document.getElementById('ota_url').value)) return;"
					  "document.getElementById('ota_sumbit').disabled = true;"
					  "document.getElementById('ota_prg').innerHTML = 'Downloading... Please wait ~30 sec';"
					  "$.ajax({"
					  "url: '/ota_url',"
					  "type: 'POST',"
					  "data: { url: document.getElementById('ota_url').value },"
					  "success: function(d, s) {"
					  "document.getElementById('ota_prg').innerHTML = 'Update started. Rebooting...';"
					  "alert('OTA update started. Wait for system reboot (~30sec).');"
					  "},"
					  "error: function(a, b, c) {"
					  "document.getElementById('ota_prg').textContent = 'Error: ' + (a.responseText || c);"
					  "document.getElementById('ota_sumbit').disabled = false;"
					  "alert('OTA update failed: ' + (a.responseText || c));"
					  "}"
					  "});"
					  "});"
					  "</script>");
#endif
	strcat(webString, "</body></html>\n");

	AsyncWebServerResponse *response = beginHtmlResponse(request, webString, strlen(webString));
	response->addHeader("About", "content");
	response->addHeader("Cache-Control", "no-cache");
	request->send(response);
}

// Splits a stored TNC2 packet (src>dst,path:info) and runs the APRS parser on
// it, so the popup shows exactly what the LAST HEARD table received.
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
	// The first handler, so it sees every request before a route does.
	fw::web::guardRequests(async_server);

	// web client handlers
	async_server.on("/", HTTP_GET, [](AsyncWebServerRequest *request)
					{ setMainPage(request); });
	async_server.on("/logout", HTTP_GET, [](AsyncWebServerRequest *request)
					{ handle_logout(request); });
#ifndef NO_WIREGUARD
	async_server.on("/vpn", HTTP_GET, [](AsyncWebServerRequest *request)
					{ request->redirect("/app#/vpn"); });
#endif
#ifdef MQTT
	async_server.on("/mqtt", HTTP_GET, [](AsyncWebServerRequest *request)
					{ request->redirect("/app#/mqtt"); });
#endif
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
	async_server.on("/about", HTTP_GET | HTTP_POST, [](AsyncWebServerRequest *request)
					{ handle_about(request); });
	fw::web::registerAssets(async_server);
	fw::web::registerApi(async_server);
	fw::web::registerSettingsApi(async_server);
	fw::web::registerCommandsApi(async_server);
	fw::web::registerMessagesApi(async_server);
	fw::web::registerDeviceApi(async_server);
	async_server.on("/storage", HTTP_GET | HTTP_POST, [](AsyncWebServerRequest *request)
					{ handle_storage(request); });
#ifdef LOG_FILE
	async_server.on("/logram", HTTP_GET, fw::web::handleRamLog);
#endif
	async_server.on("/download", HTTP_GET | HTTP_POST, [](AsyncWebServerRequest *request)
					{ handle_download(request); });
	async_server.on("/delete", HTTP_GET | HTTP_POST, [](AsyncWebServerRequest *request)
					{ handle_delete(request); });
	async_server.on("/format", HTTP_GET | HTTP_POST, [](AsyncWebServerRequest *request)
					{ handle_format(request); });

	// Route to handle the file upload
	async_server.on("/upload", HTTP_POST, fw::web::finishUpload, fw::web::handleUpload);

	async_server.on("/update", HTTP_POST, fw::web::finishFirmware, fw::web::handleFirmware);

	async_server.on("/ota_url", HTTP_POST, [](AsyncWebServerRequest *request)
					{ handle_ota_url(request); });

	async_server.on("/check_version", HTTP_GET, [](AsyncWebServerRequest *request)
					{ handle_check_version(request); });

	fw::web::registerLive(async_websocket);

	async_server.onNotFound(notFound);
	async_server.begin();
	async_websocket.begin();
}
