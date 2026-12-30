/*
 * Circle.cc
 * RVO2 Library
 *
 * SPDX-FileCopyrightText: 2008 University of North Carolina at Chapel Hill
 * SPDX-License-Identifier: Apache-2.0
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     https://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 *
 * Please send all bug reports to <geom@cs.unc.edu>.
 *
 * The authors may be contacted via:
 *
 * Jur van den Berg, Stephen J. Guy, Jamie Snape, Ming C. Lin, Dinesh Manocha
 * Dept. of Computer Science
 * 201 S. Columbia St.
 * Frederick P. Brooks, Jr. Computer Science Bldg.
 * Chapel Hill, N.C. 27599-3175
 * United States of America
 *
 * <https://gamma.cs.unc.edu/RVO2/>
 */

/*
 * @file  Circle.cc
 * @brief Example file showing a demo with 250 agents initially positioned
 *        evenly distributed on a circle attempting to move to the antipodal
 *        position on the circle.
 */

#ifndef RVO_OUTPUT_TIME_AND_POSITIONS
#define RVO_OUTPUT_TIME_AND_POSITIONS 1
#endif /* RVO_OUTPUT_TIME_AND_POSITIONS */

#include <cmath>
#include <cstddef>
#include <vector>

#if RVO_OUTPUT_TIME_AND_POSITIONS
#include <iostream>
#endif /* RVO_OUTPUT_TIME_AND_POSITIONS */

#if _OPENMP
#include <omp.h>
#endif /* _OPENMP */

#include "RVO.h"

namespace {
const float RVO_TWO_PI = 6.28318530717958647692F;

void setupScenario(
    RVO::RVOSimulator *simulator,
    std::vector<RVO::Vector2> &goals) { /* NOLINT(runtime/references) */
  /* Specify the global time step of the simulation. */
  simulator->setTimeStep(0.25F);

  /* Specify the default parameters for agents that are subsequently added. */
  simulator->setAgentDefaults(15.0F, 10U, 10.0F, 10.0F, 1.5F, 2.0F);

  /* Add agents, specifying their start position, and store their goals on the
   * opposite side of the environment. */
  for (std::size_t i = 0U; i < 250U; ++i) {
    simulator->addAgent(
        200.0F *
        RVO::Vector2(std::cos(static_cast<float>(i) * RVO_TWO_PI * 0.004F),
                     std::sin(static_cast<float>(i) * RVO_TWO_PI * 0.004F)));
    goals.push_back(-simulator->getAgentPosition(i));
  }
}

#if RVO_OUTPUT_TIME_AND_POSITIONS
void updateVisualization(RVO::RVOSimulator *simulator) {
  /* Output the current global time. */
  std::cout << simulator->getGlobalTime();

  /* Output the current position of all the agents. */
  for (std::size_t i = 0U; i < simulator->getNumAgents(); ++i) {
    std::cout << " " << simulator->getAgentPosition(i);
  }

  std::cout << std::endl;
}
#endif /* RVO_OUTPUT_TIME_AND_POSITIONS */

void setPreferredVelocities(RVO::RVOSimulator *simulator,
                            const std::vector<RVO::Vector2> &goals) {
  /* Set the preferred velocity to be a vector of unit magnitude (speed) in the
   * direction of the goal. */
#ifdef _OPENMP
#pragma omp parallel for
#endif /* _OPENMP */
  for (std::size_t i = 0U; i < simulator->getNumAgents(); ++i) {
    RVO::Vector2 goalVector = goals[i] - simulator->getAgentPosition(i);

    if (RVO::absSq(goalVector) > 1.0F) {
      goalVector = RVO::normalize(goalVector);
    }

    simulator->setAgentPrefVelocity(i, goalVector);
  }
}

bool reachedGoal(RVO::RVOSimulator *simulator,
                 const std::vector<RVO::Vector2> &goals) {
  /* Check if all agents have reached their goals. */
  for (std::size_t i = 0U; i < simulator->getNumAgents(); ++i) {
    if (RVO::absSq(simulator->getAgentPosition(i) - goals[i]) >
        simulator->getAgentRadius(i) * simulator->getAgentRadius(i)) {
      return false;
    }
  }

  return true;
}
} /* namespace */


#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <cstdio>
#include <cstring>

namespace {
RVO::RVOSimulator *visualSim = nullptr;
std::vector<RVO::Vector2> visualGoals;
bool paused = false;
bool finished = false;
void resetVisual() {
  delete visualSim;
  visualSim = new RVO::RVOSimulator();
  visualGoals.clear();
  setupScenario(visualSim, visualGoals);
  finished = false;
  paused = false;
}
LRESULT CALLBACK circleWindow(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
  switch (msg) {
    case WM_TIMER:
      if (!paused && !finished) {
        for (int j = 0; j < 4 && !finished; ++j) {
          setPreferredVelocities(visualSim, visualGoals);
          visualSim->doStep();
          finished = reachedGoal(visualSim, visualGoals);
        }
        InvalidateRect(hwnd, nullptr, FALSE);
      }
      return 0;
    case WM_KEYDOWN:
      if (wp == VK_SPACE) paused = !paused;
      if (wp == 'R') resetVisual();
      if (wp == VK_ESCAPE) DestroyWindow(hwnd);
      else InvalidateRect(hwnd, nullptr, FALSE);
      return 0;
    case WM_SIZE:
      InvalidateRect(hwnd, nullptr, FALSE);
      return 0;
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {
      PAINTSTRUCT ps;
      HDC dc = BeginPaint(hwnd, &ps);
      RECT rect; GetClientRect(hwnd, &rect);
      int w = rect.right, h = rect.bottom;
      if (w > 0 && h > 0) {
        HDC mem = CreateCompatibleDC(dc);
        HBITMAP bitmap = CreateCompatibleBitmap(dc, w, h);
        HGDIOBJ oldBitmap = SelectObject(mem, bitmap);
        HBRUSH bg = CreateSolidBrush(RGB(20, 27, 42));
        FillRect(mem, &rect, bg); DeleteObject(bg);
        float scale = static_cast<float>(w < h-60 ? w : h-60) / 450.0F;
        if (scale < 0.1F) scale = 0.1F;
        int cx = w/2, cy = (h+45)/2;
        HPEN ring = CreatePen(PS_SOLID, 1, RGB(70, 85, 105));
        HGDIOBJ oldPen = SelectObject(mem, ring);
        HGDIOBJ oldBrush = SelectObject(mem, GetStockObject(NULL_BRUSH));
        int radius = static_cast<int>(200*scale);
        Ellipse(mem, cx-radius, cy-radius, cx+radius, cy+radius);
        SelectObject(mem, GetStockObject(NULL_PEN));
        HBRUSH colors[4] = {CreateSolidBrush(RGB(75,170,255)), CreateSolidBrush(RGB(255,170,80)), CreateSolidBrush(RGB(90,220,170)), CreateSolidBrush(RGB(200,125,255))};
        for (std::size_t i=0; i<visualSim->getNumAgents(); ++i) {
          const RVO::Vector2 &p = visualSim->getAgentPosition(i);
          int x = cx+static_cast<int>(p.x()*scale), y = cy-static_cast<int>(p.y()*scale);
          int r = static_cast<int>(visualSim->getAgentRadius(i)*scale+0.5F); if(r<3) r=3;
          SelectObject(mem, colors[(i*4)/visualSim->getNumAgents()]);
          Ellipse(mem,x-r,y-r,x+r+1,y+r+1);
        }
        SelectObject(mem, oldBrush); SelectObject(mem, oldPen); DeleteObject(ring);
        for(int i=0;i<4;++i) DeleteObject(colors[i]);
        SetBkMode(mem, TRANSPARENT); SetTextColor(mem, RGB(235,240,250));
        char line[160]; std::snprintf(line,sizeof(line),"RVO2 Circle | 250 agents | t = %.1f s | %s",visualSim->getGlobalTime(),finished?"Finished":paused?"Paused":"Running");
        TextOutA(mem,16,12,line,static_cast<int>(std::strlen(line)));
        const char *help="SPACE: pause / resume    R: restart    ESC: close";
        TextOutA(mem,16,34,help,static_cast<int>(std::strlen(help)));
        BitBlt(dc,0,0,w,h,mem,0,0,SRCCOPY);
        SelectObject(mem,oldBitmap); DeleteObject(bitmap); DeleteDC(mem);
      }
      EndPaint(hwnd,&ps); return 0;
    }
    case WM_DESTROY: KillTimer(hwnd,1); PostQuitMessage(0); return 0;
  }
  return DefWindowProcA(hwnd,msg,wp,lp);
}
int runVisual() {
  resetVisual();
  HINSTANCE instance=GetModuleHandleA(nullptr);
  WNDCLASSA wc = {}; wc.lpfnWndProc=circleWindow; wc.hInstance=instance;
  wc.lpszClassName="RVO2CircleVisual"; wc.hCursor=LoadCursorA(nullptr,MAKEINTRESOURCEA(32512));
  if (!RegisterClassA(&wc)) { delete visualSim; return 1; }
  HWND hwnd=CreateWindowExA(0,wc.lpszClassName,"RVO2 - Circle simulation",WS_OVERLAPPEDWINDOW,CW_USEDEFAULT,CW_USEDEFAULT,850,850,nullptr,nullptr,instance,nullptr);
  if (!hwnd) { delete visualSim; return 1; }
  ShowWindow(hwnd,SW_SHOW); UpdateWindow(hwnd); SetTimer(hwnd,1,16,nullptr);
  MSG msg; while(GetMessageA(&msg,nullptr,0,0)>0) { TranslateMessage(&msg); DispatchMessageA(&msg); }
  delete visualSim; visualSim=nullptr; return 0;
}
}
#endif

int main(int argc, char **argv) {
#ifdef _WIN32
  if (argc < 2 || std::strcmp(argv[1], "--headless") != 0) return runVisual();
#else
  (void)argc; (void)argv;
#endif
  /* Store the goals of the agents. */
  std::vector<RVO::Vector2> goals;

  /* Create a new simulator instance. */
  RVO::RVOSimulator *simulator = new RVO::RVOSimulator();

  /* Set up the scenario. */
  setupScenario(simulator, goals);

  /* Perform and manipulate the simulation. */
  do {
#if RVO_OUTPUT_TIME_AND_POSITIONS
    updateVisualization(simulator);
#endif /* RVO_OUTPUT_TIME_AND_POSITIONS */
    setPreferredVelocities(simulator, goals);
    simulator->doStep();
  } while (!reachedGoal(simulator, goals));

  delete simulator;

  return 0;
}
