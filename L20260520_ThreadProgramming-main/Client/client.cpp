#define _WINSOCK_DEPRECATED_NO_WARNINGS


#include "ChatPacket.h"
#include "NetUtil.h"

#include <winsock2.h>
#include <Windows.h>
#include <iostream>
#include <process.h>
#include <conio.h>
#include <mutex>
#include <queue>
#include "SDL.h"

std::mutex SessionMutex;




#pragma comment(lib, "ws2_32")
#pragma comment(lib, "NetCommon")
#pragma comment(lib, "SDL2")
#pragma comment(lib, "SDL2main")


using namespace std;

char SendBuffer[1024] = { 0, };
char RecvBuffer[1024] = { 0, };

bool IsRecvThreadRunning = true;
bool IsSendThreadRunning = true;

//SDL관련 전역변수 추가 (내가)---
const int GRID_SIZE = 32; //박스 크기
SDL_Window* GWindow = nullptr;
SDL_Renderer* GRenderer = nullptr;

int GKeyCode = 0;
bool GIsMoved = false;


//--------------------------------

//ActorList
SessionManager MySessionManager;
SOCKET MyClientID;

void Render()
{
	if (!GRenderer) return; //Grender가 아니면 리턴

	//화면 지우기
	SDL_SetRenderDrawColor(GRenderer, 0, 0, 0, 0); //검은색으로 
	SDL_RenderClear(GRenderer);

	std::lock_guard<std::mutex> Lock(SessionMutex);

	//현재 접속 중인 플레이어 박스 그리기
	for (auto Player : MySessionManager.SessionList)
	{
		//장부에 저장된 고유 랜덤 생상 가져옴
		SDL_SetRenderDrawColor(GRenderer, Player.R, Player.G, Player.B, 0);

		//SDL창에 그릴 박스과 위치 크기 계산
		SDL_Rect PlayerRect;
		PlayerRect.x = Player.X * GRID_SIZE;
		PlayerRect.y = Player.Y * GRID_SIZE;
		PlayerRect.w = GRID_SIZE - 2;
		PlayerRect.h = GRID_SIZE - 2;


		SDL_RenderFillRect(GRenderer, &PlayerRect);

	}
	
	//그릴도화지를 모니터 화면에 물리적으로 갱신
	SDL_RenderPresent(GRenderer);


	// 콘솔에 글자로 출력하기---------------------
	system("cls");

	for (auto Player : MySessionManager.SessionList)
	{
		COORD Where;
		Where.X = Player.X;
		Where.Y = Player.Y;
		SetConsoleCursorPosition(GetStdHandle(STD_OUTPUT_HANDLE), Where);
		std::cout << (char)Player.Shape << endl;
	}
	//-------------------------------------------
}


void ProcessPacket(SOCKET ProcessSocket, const char* InBuffer, const Header& InHeader)
{

	std::lock_guard<std::mutex> Lock(SessionMutex);
	switch ((EPacketType)InHeader.PacketType)
	{
	case EPacketType::S2C_Login:
	{
		S2C_Login LoginPacket;
		LoginPacket.Parse(InBuffer);
		//std::cout << LoginPacket.ToString() << endl;
		MyClientID = LoginPacket.ClientSocketID;
	}
	break;
	case EPacketType::S2C_Spawn:
	{
		S2C_Spawn SpawnData;
		SpawnData.Parse(InBuffer);
		//std::cout << SpawnData.ToString() << endl;

		Session InSession;
		InSession.ClientSocket = SpawnData.ClientSocket;
		InSession.Shape = SpawnData.Shape;
		InSession.X = SpawnData.X;
		InSession.Y = SpawnData.Y;

		InSession.R = rand() % 201 + 55;
		InSession.G = rand() % 201 + 55;
		InSession.B = rand() % 201 + 55;

		//InSession.R = SpawnData.R;
		//InSession.G = SpawnData.G;
		//InSession.B = SpawnData.B;
		{
			std::lock_guard<std::mutex> Lock(SessionMutex);
			MySessionManager.Add(InSession);
		}
	}
	break;
	case EPacketType::S2C_Move:
	{
		S2C_Move MoveData;
		MoveData.Parse(InBuffer);
		Session* FindSession = MySessionManager.GetSession(MoveData.ClientSocket);
		FindSession->X = MoveData.X;
		FindSession->Y = MoveData.Y;

		//std::cout << MoveData.ToString() << endl;
		
	}
	break;
	case EPacketType::S2C_Destroy:
	{
		S2C_Destroy DestroyPacket;
		DestroyPacket.Parse(InBuffer);

		Session* FindSession = MySessionManager.GetSession(DestroyPacket.ClientSocket);

		//std::cout << "Quit : " << FindSession->ClientSocket << endl;
		{
			std::lock_guard<std::mutex> Lock(SessionMutex);

			MySessionManager.Delete(*FindSession);
		}

	}
	break;
	}


}

unsigned WINAPI RecvThread(void* Argument)
{
	SOCKET ServerSocket = *(SOCKET*)Argument;

	while (IsRecvThreadRunning)
	{
		unsigned short PacketSize = 0;

		//header
		Header DataHeader;
		int RecvBytes = RecvAll(ServerSocket, (char*)&DataHeader, HeaderSize);
		if (RecvBytes <= 0)
		{
			std::cout << "header recv fail " << endl;
			break;
		}

		DataHeader.NetworkToHost();

		memset(RecvBuffer, 0, sizeof(RecvBuffer));
		//data JSON
		RecvBytes = RecvAll(ServerSocket, RecvBuffer, DataHeader.PacketSize);
		if (RecvBytes <= 0)
		{
			std::cout << "Data recv fail " << endl;
			break;
		}

		ProcessPacket(ServerSocket, RecvBuffer, DataHeader);
	}


	return 0;
}

unsigned WINAPI SendThread(void* Argument)
{
	//책임은 사용하는 놈이 진다.
	SOCKET ServerSocket = *(SOCKET*)Argument;

	while (IsSendThreadRunning)
	{
		int KeyCode = _getch();

		if (!(KeyCode == 'w' ||
			KeyCode == 'W' ||
			KeyCode == 'a' ||
			KeyCode == 'A' ||
			KeyCode == 's' ||
			KeyCode == 'S' ||
			KeyCode == 'd' ||
			KeyCode == 'D'))
		{
			continue;
		}


		C2S_Move MoveData;
		MoveData.ClientSocket = MyClientID;
		MoveData.Direction = KeyCode;


		//header
		Header DataHeader;
		DataHeader.MakeHeader((int)(MoveData.ToString().length()), EPacketType::C2S_Move);
		int SentBytes = SendAll(ServerSocket, (char*)&DataHeader, HeaderSize);
		if (SentBytes <= 0)
		{
			std::cout << "header send fail." << endl;
		}

		//Data
		SentBytes = SendAll(ServerSocket, MoveData.ToString().c_str(), (int)(MoveData.ToString().length()));
		if (SentBytes <= 0)
		{
			std::cout << "Data send fail." << endl;
		}


	}

	return 0;
}

int SDL_main(int Argc, char* Argv[])
{
	std::cout << "client " << endl;
	//----------------------
	SDL_Init(SDL_INIT_VIDEO);

	GWindow = SDL_CreateWindow("SDL", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
		800,600, SDL_WINDOW_SHOWN);

	GRenderer = SDL_CreateRenderer(GWindow, -1, SDL_RENDERER_ACCELERATED);

	Render();

	//------------------------

	WSAData wsaData;

	WSAStartup(MAKEWORD(2, 2), &wsaData);

	SOCKET ServerSocket = socket(PF_INET, SOCK_STREAM, IPPROTO_TCP);

	SOCKADDR_IN ServerSockAddr;
	memset(&ServerSockAddr, 0, sizeof(ServerSockAddr));
	ServerSockAddr.sin_family = AF_INET;
	//ServerSockAddr.sin_addr.s_addr = inet_addr("192.168.0.95");
	ServerSockAddr.sin_addr.s_addr = inet_addr("127.0.0.1");
	ServerSockAddr.sin_port = htons(35000);

	connect(ServerSocket, (SOCKADDR*)&ServerSockAddr, sizeof(ServerSockAddr));

	std::cout << "client connect" << endl;

	C2S_Login LoginData;
	LoginData.UserID = "junios";
	LoginData.HashKey = "1as3f356dsd6gyhg";

	Header LoginHeader;
	LoginHeader.MakeHeader(static_cast<unsigned short>(LoginData.ToString().length()), EPacketType::C2S_Login);

	//Login 요청
	if (SendAll(ServerSocket, (char*)&LoginHeader, HeaderSize) <= 0)
	{
		std::cout << "login header Error" << endl;
	}

	if (SendAll(ServerSocket, LoginData.ToString().c_str(), (int)LoginData.ToString().length()) <= 0)
	{
		std::cout << "login data Error" << endl;
	}

	HANDLE ThreadHandles[2] = { 0, };

	//nonblocking, asynchrous
	ThreadHandles[0] = (HANDLE)_beginthreadex(0, 0, RecvThread, &ServerSocket, /*CREATE_SUSPENDED*/0, 0);
	ThreadHandles[1] = (HANDLE)_beginthreadex(0, 0, SendThread, &ServerSocket, /*CREATE_SUSPENDED*/0, 0);
	//ResumeThread(ThreadHandles[0]);
	//ResumeThread(ThreadHandles[1]);
	//SuspendThread(ThreadHandles[0]);
	//SuspendThread(ThreadHandles[1]);




	//------------------------
	bool bQuit = false;
	SDL_Event e;
	while (!bQuit)
	{
		while (SDL_PollEvent(&e) != 0)
		{
			if (e.type == SDL_QUIT) // 창 닫기 버튼을 누르면 종료
			{
				bQuit = true;
			}
		}


		Render();
		Sleep(10); // CPU 과점유 방지
	}

	//--------------------------
	//TerminateThread(ThreadHandles[0], 0);
	//TerminateThread(ThreadHandles[1], 0);
	IsSendThreadRunning = false;
	IsRecvThreadRunning = false;
	//blocking
	WaitForMultipleObjects(2, ThreadHandles, FALSE, INFINITE);

	closesocket(ServerSocket);

	cout << "End Thread" << endl;

	CloseHandle(ThreadHandles[0]);
	CloseHandle(ThreadHandles[1]);

	WSACleanup();

	//SDL 자원해제
	SDL_DestroyRenderer(GRenderer);
	SDL_DestroyWindow(GWindow);
	SDL_Quit();

	return 0;

}