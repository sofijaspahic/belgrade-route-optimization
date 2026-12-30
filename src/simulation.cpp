#include "simulation.hpp"

#include <RVO.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <fstream>
#include <iomanip>
#include <limits>
#include <map>
#include <ostream>
#include <random>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace smart {
namespace {

constexpr float PI = 3.14159265358979323846F;
constexpr float ROAD_HALF_WIDTH = 5.5F;
constexpr float CROSSING_CENTER = 8.0F;
constexpr float CROSSING_HALF_WIDTH = 1.5F;
constexpr float CURB_LINE = 6.15F;
constexpr float STOP_LINE = 10.2F;
constexpr float LANE_OFFSET = 2.3F;
constexpr float WORLD_BOUND = 30.0F;
constexpr float CAR_LENGTH = 4.4F;
constexpr float CAR_WIDTH = 1.8F;
constexpr float CAR_HALF_LENGTH = CAR_LENGTH * 0.5F;
constexpr float CAR_HALF_WIDTH = CAR_WIDTH * 0.5F;
constexpr float CAR_FOLLOWING_GAP = CAR_LENGTH + 2.0F;
constexpr float CAR_STOP_PROGRESS =
    ROAD_HALF_WIDTH - (STOP_LINE + CAR_HALF_LENGTH);
constexpr float CAR_ACCELERATION = 1.8F;
constexpr float CAR_BRAKING = 4.0F;
constexpr float CAR_SPEED_LIMIT = 4.5F;
constexpr float CLEAR_CONFLICT_DISTANCE =
    (CROSSING_CENTER + CROSSING_HALF_WIDTH + CAR_HALF_LENGTH) - ROAD_HALF_WIDTH;

struct Vec2 {
  float x = 0.0F;
  float y = 0.0F;
};

Vec2 operator+(Vec2 a, Vec2 b) { return {a.x + b.x, a.y + b.y}; }
Vec2 operator-(Vec2 a, Vec2 b) { return {a.x - b.x, a.y - b.y}; }
Vec2 operator*(Vec2 a, float scalar) { return {a.x * scalar, a.y * scalar}; }

float dot(Vec2 a, Vec2 b) { return a.x * b.x + a.y * b.y; }
float lengthSquared(Vec2 value) { return dot(value, value); }
float length(Vec2 value) { return std::sqrt(lengthSquared(value)); }

Vec2 normalized(Vec2 value) {
  const float magnitude = length(value);
  return magnitude > 1.0e-6F ? value * (1.0F / magnitude) : Vec2{};
}

enum class Kind { Pedestrian, Bicycle };
enum class Approach { North = 0, East = 1, South = 2, West = 3 };
enum class Turn { Straight = 0, Right = 1, Left = 2 };
enum class CarStage { Approach, Reserved, Exit, Done };

using Signals = SignalState;

struct Route {
  Approach approach = Approach::North;
  Approach exit = Approach::South;
  Turn turn = Turn::Straight;
  std::vector<Vec2> curve;
  std::vector<float> cumulative;
  float curveLength = 0.0F;
};

struct Pose {
  Vec2 position;
  Vec2 forward;
  float heading = 0.0F;
};

struct Walker {
  std::size_t agentIndex = 0U;
  Kind kind = Kind::Pedestrian;
  Vec2 start;
  Vec2 goal;
  float crossingCoordinate = 0.0F;
  int axis = 0; // 0: move along y, 1: move along x
  int direction = 1;
  float radius = 0.34F;
  float preferredSpeed = 1.25F;
  float maxSpeed = 1.3F;
  float spawnTime = 0.0F;
  bool active = false;
  bool entered = false;
  bool cleared = false;
  bool done = false;
};

struct Car {
  int id = 0;
  Route route;
  float progress = 0.0F;
  float speed = 0.0F;
  CarStage stage = CarStage::Approach;
  bool completionCounted = false;
};

Signals signalsAt(float time) {
  const float phase = std::fmod(time, 56.0F);
  Signals signals;
  signals.northSouth = phase < 16.0F;
  signals.eastWest = phase >= 19.0F && phase < 35.0F;
  signals.vulnerable = phase >= 38.0F && phase < 51.0F;
  return signals;
}

bool vehicleGreen(Approach approach, const Signals &signals) {
  return (approach == Approach::North || approach == Approach::South)
             ? signals.northSouth
             : signals.eastWest;
}

Approach exitFor(Approach approach, Turn turn) {
  const int value = static_cast<int>(approach);
  if (turn == Turn::Straight) {
    return static_cast<Approach>((value + 2) % 4);
  }
  if (turn == Turn::Right) {
    return static_cast<Approach>((value + 3) % 4);
  }
  return static_cast<Approach>((value + 1) % 4);
}

Vec2 incomingPosition(Approach approach, float radialDistance) {
  switch (approach) {
  case Approach::North:
    return {-LANE_OFFSET, radialDistance};
  case Approach::East:
    return {radialDistance, LANE_OFFSET};
  case Approach::South:
    return {LANE_OFFSET, -radialDistance};
  case Approach::West:
    return {-radialDistance, -LANE_OFFSET};
  }
  return {};
}

Vec2 outgoingPosition(Approach exit, float radialDistance) {
  switch (exit) {
  case Approach::North:
    return {LANE_OFFSET, radialDistance};
  case Approach::East:
    return {radialDistance, -LANE_OFFSET};
  case Approach::South:
    return {-LANE_OFFSET, -radialDistance};
  case Approach::West:
    return {-radialDistance, LANE_OFFSET};
  }
  return {};
}

Vec2 incomingDirection(Approach approach) {
  switch (approach) {
  case Approach::North:
    return {0.0F, -1.0F};
  case Approach::East:
    return {-1.0F, 0.0F};
  case Approach::South:
    return {0.0F, 1.0F};
  case Approach::West:
    return {1.0F, 0.0F};
  }
  return {};
}

Vec2 outgoingDirection(Approach exit) {
  switch (exit) {
  case Approach::North:
    return {0.0F, 1.0F};
  case Approach::East:
    return {1.0F, 0.0F};
  case Approach::South:
    return {0.0F, -1.0F};
  case Approach::West:
    return {-1.0F, 0.0F};
  }
  return {};
}

Route makeRoute(Approach approach, Turn turn) {
  Route route;
  route.approach = approach;
  route.exit = exitFor(approach, turn);
  route.turn = turn;

  const Vec2 p0 = incomingPosition(approach, ROAD_HALF_WIDTH);
  const Vec2 p3 = outgoingPosition(route.exit, ROAD_HALF_WIDTH);
  const float tangent = turn == Turn::Right ? 3.0F : (turn == Turn::Left ? 5.5F : 3.7F);
  const Vec2 p1 = p0 + incomingDirection(approach) * tangent;
  const Vec2 p2 = p3 - outgoingDirection(route.exit) * tangent;

  constexpr int samples = 32;
  route.curve.reserve(samples + 1);
  route.cumulative.reserve(samples + 1);
  for (int i = 0; i <= samples; ++i) {
    const float t = static_cast<float>(i) / static_cast<float>(samples);
    const float u = 1.0F - t;
    route.curve.push_back(p0 * (u * u * u) + p1 * (3.0F * u * u * t) +
                          p2 * (3.0F * u * t * t) + p3 * (t * t * t));
    if (i == 0) {
      route.cumulative.push_back(0.0F);
    } else {
      route.cumulative.push_back(route.cumulative.back() +
                                 length(route.curve[i] - route.curve[i - 1]));
    }
  }
  route.curveLength = route.cumulative.back();
  return route;
}

Pose poseAt(const Route &route, float progress) {
  Pose pose;
  if (progress <= 0.0F) {
    pose.position = incomingPosition(route.approach, ROAD_HALF_WIDTH - progress);
    pose.forward = incomingDirection(route.approach);
  } else if (progress < route.curveLength) {
    const auto upper = std::upper_bound(route.cumulative.begin(), route.cumulative.end(), progress);
    const std::size_t right = static_cast<std::size_t>(upper - route.cumulative.begin());
    const std::size_t boundedRight = std::min(right, route.curve.size() - 1U);
    const std::size_t left = boundedRight - 1U;
    const float segmentLength = route.cumulative[boundedRight] - route.cumulative[left];
    const float t = segmentLength > 1.0e-6F
                        ? (progress - route.cumulative[left]) / segmentLength
                        : 0.0F;
    pose.position = route.curve[left] * (1.0F - t) + route.curve[boundedRight] * t;
    pose.forward = normalized(route.curve[boundedRight] - route.curve[left]);
  } else {
    const float radialDistance = ROAD_HALF_WIDTH + progress - route.curveLength;
    pose.position = outgoingPosition(route.exit, radialDistance);
    pose.forward = outgoingDirection(route.exit);
  }
  pose.heading = std::atan2(pose.forward.y, pose.forward.x);
  return pose;
}

const char *turnName(Turn turn) {
  switch (turn) {
  case Turn::Straight:
    return "straight";
  case Turn::Right:
    return "right";
  case Turn::Left:
    return "left";
  }
  return "unknown";
}

const char *approachName(Approach approach) {
  switch (approach) {
  case Approach::North:
    return "north";
  case Approach::East:
    return "east";
  case Approach::South:
    return "south";
  case Approach::West:
    return "west";
  }
  return "unknown";
}

void addRectangleObstacle(RVO::RVOSimulator &sim, float minX, float minY,
                          float maxX, float maxY) {
  std::vector<RVO::Vector2> vertices;
  vertices.emplace_back(minX, minY);
  vertices.emplace_back(maxX, minY);
  vertices.emplace_back(maxX, maxY);
  vertices.emplace_back(minX, maxY);
  sim.addObstacle(vertices);
}

void addForbiddenRoadObstacles(RVO::RVOSimulator &sim) {
  const float inner = CROSSING_CENTER - CROSSING_HALF_WIDTH;
  const float outer = CROSSING_CENTER + CROSSING_HALF_WIDTH;
  const float bound = WORLD_BOUND + 12.0F;

  addRectangleObstacle(sim, -ROAD_HALF_WIDTH, -ROAD_HALF_WIDTH,
                       ROAD_HALF_WIDTH, ROAD_HALF_WIDTH);
  addRectangleObstacle(sim, ROAD_HALF_WIDTH, -ROAD_HALF_WIDTH, inner,
                       ROAD_HALF_WIDTH);
  addRectangleObstacle(sim, outer, -ROAD_HALF_WIDTH, bound, ROAD_HALF_WIDTH);
  addRectangleObstacle(sim, -inner, -ROAD_HALF_WIDTH, -ROAD_HALF_WIDTH,
                       ROAD_HALF_WIDTH);
  addRectangleObstacle(sim, -bound, -ROAD_HALF_WIDTH, -outer, ROAD_HALF_WIDTH);
  addRectangleObstacle(sim, -ROAD_HALF_WIDTH, ROAD_HALF_WIDTH,
                       ROAD_HALF_WIDTH, inner);
  addRectangleObstacle(sim, -ROAD_HALF_WIDTH, outer, ROAD_HALF_WIDTH, bound);
  addRectangleObstacle(sim, -ROAD_HALF_WIDTH, -inner, ROAD_HALF_WIDTH,
                       -ROAD_HALF_WIDTH);
  addRectangleObstacle(sim, -ROAD_HALF_WIDTH, -bound, ROAD_HALF_WIDTH, -outer);
  sim.processObstacles();
}

Vec2 walkerPosition(const RVO::RVOSimulator &sim, const Walker &walker) {
  const RVO::Vector2 value = sim.getAgentPosition(walker.agentIndex);
  return {value.x(), value.y()};
}

float walkerAlong(Vec2 position, const Walker &walker) {
  return walker.axis == 0 ? position.y : position.x;
}

bool vulnerableUserInConflict(const std::vector<Walker> &walkers,
                              const RVO::RVOSimulator &sim) {
  for (const Walker &walker : walkers) {
    if (!walker.active || walker.done) {
      continue;
    }
    const Vec2 position = walkerPosition(sim, walker);
    if (std::fabs(position.x) < ROAD_HALF_WIDTH + walker.radius ||
        std::fabs(position.y) < ROAD_HALF_WIDTH + walker.radius) {
      return true;
    }
  }
  return false;
}

bool isForbiddenRoadPoint(Vec2 position) {
  const float ax = std::fabs(position.x);
  const float ay = std::fabs(position.y);
  if (ax < ROAD_HALF_WIDTH - 0.02F && ay < ROAD_HALF_WIDTH - 0.02F) {
    return true;
  }
  if (ay < ROAD_HALF_WIDTH - 0.02F && ax > ROAD_HALF_WIDTH &&
      std::fabs(ax - CROSSING_CENTER) > CROSSING_HALF_WIDTH + 0.02F) {
    return true;
  }
  return ax < ROAD_HALF_WIDTH - 0.02F && ay > ROAD_HALF_WIDTH &&
         std::fabs(ay - CROSSING_CENTER) > CROSSING_HALF_WIDTH + 0.02F;
}

bool orientedCarsOverlap(const Pose &a, const Pose &b) {
  const Vec2 aSide{-a.forward.y, a.forward.x};
  const Vec2 bSide{-b.forward.y, b.forward.x};
  const Vec2 centerDelta = b.position - a.position;
  const std::array<Vec2, 4> axes{a.forward, aSide, b.forward, bSide};

  for (const Vec2 axis : axes) {
    const float aProjection = CAR_HALF_LENGTH * std::fabs(dot(axis, a.forward)) +
                              CAR_HALF_WIDTH * std::fabs(dot(axis, aSide));
    const float bProjection = CAR_HALF_LENGTH * std::fabs(dot(axis, b.forward)) +
                              CAR_HALF_WIDTH * std::fabs(dot(axis, bSide));
    if (std::fabs(dot(centerDelta, axis)) >= aProjection + bProjection - 0.01F) {
      return false;
    }
  }
  return true;
}

bool carCircleOverlap(const Pose &car, Vec2 center, float radius) {
  const Vec2 side{-car.forward.y, car.forward.x};
  const Vec2 delta = center - car.position;
  const float localForward = std::fabs(dot(delta, car.forward));
  const float localSide = std::fabs(dot(delta, side));
  const float dx = std::max(0.0F, localForward - CAR_HALF_LENGTH);
  const float dy = std::max(0.0F, localSide - CAR_HALF_WIDTH);
  return dx * dx + dy * dy < (radius - 0.01F) * (radius - 0.01F);
}

using Cell = std::pair<int, int>;

Cell cellFor(Vec2 position, float size) {
  return {static_cast<int>(std::floor(position.x / size)),
          static_cast<int>(std::floor(position.y / size))};
}

void validateState(const std::vector<Walker> &walkers,
                   const std::vector<Car> &cars, const RVO::RVOSimulator &sim,
                   SafetyMetrics &metrics) {
  std::vector<Vec2> positions;
  positions.resize(walkers.size());
  for (std::size_t i = 0; i < walkers.size(); ++i) {
    const Walker &walker = walkers[i];
    const Vec2 position = walkerPosition(sim, walker);
    positions[i] = position;
    if (!walker.active || walker.done) {
      continue;
    }
    if (isForbiddenRoadPoint(position)) {
      ++metrics.forbiddenAreaViolations;
    }
    const float along = walkerAlong(position, walker);
    if (std::fabs(along) < ROAD_HALF_WIDTH - 0.02F) {
      const float lateral = walker.axis == 0 ? position.x : position.y;
      const float sign = walker.crossingCoordinate >= 0.0F ? 1.0F : -1.0F;
      const float signedLateral = sign * lateral;
      if (signedLateral < CROSSING_CENTER - CROSSING_HALF_WIDTH ||
          signedLateral > CROSSING_CENTER + CROSSING_HALF_WIDTH) {
        ++metrics.forbiddenAreaViolations;
      }
    }
  }

  constexpr float vulnerableCellSize = 2.5F;
  std::map<Cell, std::vector<std::size_t>> vulnerableGrid;
  for (std::size_t i = 0; i < walkers.size(); ++i) {
    if (!walkers[i].active || walkers[i].done) {
      continue;
    }
    const Cell cell = cellFor(positions[i], vulnerableCellSize);
    for (int dx = -1; dx <= 1; ++dx) {
      for (int dy = -1; dy <= 1; ++dy) {
        const auto found = vulnerableGrid.find({cell.first + dx, cell.second + dy});
        if (found == vulnerableGrid.end()) {
          continue;
        }
        for (const std::size_t j : found->second) {
          const float clearance = length(positions[i] - positions[j]) -
                                  walkers[i].radius - walkers[j].radius;
          metrics.minimumVulnerableClearance =
              std::min(metrics.minimumVulnerableClearance, clearance);
          if (clearance < -0.02F) {
            ++metrics.vulnerableOverlaps;
          }
        }
      }
    }
    vulnerableGrid[cell].push_back(i);
  }

  constexpr float carCellSize = 5.0F;
  std::map<Cell, std::vector<std::size_t>> carGrid;
  std::vector<Pose> carPoses;
  carPoses.reserve(cars.size());
  for (const Car &car : cars) {
    carPoses.push_back(poseAt(car.route, car.progress));
  }

  for (std::size_t i = 0; i < cars.size(); ++i) {
    if (cars[i].stage == CarStage::Done) {
      continue;
    }
    const Cell cell = cellFor(carPoses[i].position, carCellSize);
    for (int dx = -1; dx <= 1; ++dx) {
      for (int dy = -1; dy <= 1; ++dy) {
        const auto found = carGrid.find({cell.first + dx, cell.second + dy});
        if (found == carGrid.end()) {
          continue;
        }
        for (const std::size_t j : found->second) {
          if (orientedCarsOverlap(carPoses[i], carPoses[j])) {
            ++metrics.carOverlaps;
          }
        }
      }
    }
    carGrid[cell].push_back(i);
  }

  std::map<Cell, std::vector<std::size_t>> coarseVulnerableGrid;
  for (std::size_t i = 0; i < positions.size(); ++i) {
    if (!walkers[i].active || walkers[i].done) {
      continue;
    }
    coarseVulnerableGrid[cellFor(positions[i], carCellSize)].push_back(i);
  }
  for (std::size_t i = 0; i < cars.size(); ++i) {
    if (cars[i].stage == CarStage::Done) {
      continue;
    }
    const Cell cell = cellFor(carPoses[i].position, carCellSize);
    for (int dx = -1; dx <= 1; ++dx) {
      for (int dy = -1; dy <= 1; ++dy) {
        const auto found = coarseVulnerableGrid.find({cell.first + dx, cell.second + dy});
        if (found == coarseVulnerableGrid.end()) {
          continue;
        }
        for (const std::size_t walkerIndex : found->second) {
          if (carCircleOverlap(carPoses[i], positions[walkerIndex],
                               walkers[walkerIndex].radius)) {
            ++metrics.carVulnerableOverlaps;
          }
        }
      }
    }
  }
}

float speedLimitFor(const Car &car) {
  if (car.progress <= 0.0F || car.progress >= car.route.curveLength) {
    return CAR_SPEED_LIMIT;
  }
  if (car.route.turn == Turn::Right) {
    return 2.4F;
  }
  if (car.route.turn == Turn::Left) {
    return 3.0F;
  }
  return CAR_SPEED_LIMIT;
}

void countCarCompletion(Car &car, SafetyMetrics &metrics) {
  if (car.completionCounted) {
    return;
  }
  car.completionCounted = true;
  ++metrics.completedCars;
  if (car.route.turn == Turn::Straight) {
    ++metrics.completedStraight;
  } else if (car.route.turn == Turn::Right) {
    ++metrics.completedRight;
  } else {
    ++metrics.completedLeft;
  }
}

void updateCars(std::vector<Car> &cars, const Signals &signals, float timeStep,
                int &reservationOwner, bool vulnerableConflict,
                SafetyMetrics &metrics) {
  if (reservationOwner < 0 && !vulnerableConflict) {
    int selected = -1;
    float selectedProgress = -std::numeric_limits<float>::infinity();
    for (std::size_t i = 0; i < cars.size(); ++i) {
      const Car &car = cars[i];
      if (car.stage != CarStage::Approach ||
          !vehicleGreen(car.route.approach, signals) ||
          car.progress < CAR_STOP_PROGRESS - 0.08F) {
        continue;
      }
      if (car.progress > selectedProgress) {
        selected = static_cast<int>(i);
        selectedProgress = car.progress;
      }
    }
    if (selected >= 0) {
      reservationOwner = cars[static_cast<std::size_t>(selected)].id;
      cars[static_cast<std::size_t>(selected)].stage = CarStage::Reserved;
    }
  }

  std::vector<float> limits(cars.size(), std::numeric_limits<float>::infinity());
  for (std::size_t i = 0; i < cars.size(); ++i) {
    if (cars[i].stage == CarStage::Approach) {
      limits[i] = CAR_STOP_PROGRESS;
    }
  }

  for (int approachValue = 0; approachValue < 4; ++approachValue) {
    std::vector<std::size_t> indices;
    for (std::size_t i = 0; i < cars.size(); ++i) {
      if (cars[i].stage == CarStage::Approach &&
          static_cast<int>(cars[i].route.approach) == approachValue) {
        indices.push_back(i);
      }
    }
    std::sort(indices.begin(), indices.end(), [&](std::size_t a, std::size_t b) {
      return cars[a].progress > cars[b].progress;
    });
    for (std::size_t i = 1; i < indices.size(); ++i) {
      limits[indices[i]] =
          std::min(limits[indices[i]], cars[indices[i - 1]].progress - CAR_FOLLOWING_GAP);
    }
  }

  for (int exitValue = 0; exitValue < 4; ++exitValue) {
    std::vector<std::size_t> indices;
    for (std::size_t i = 0; i < cars.size(); ++i) {
      if (cars[i].stage == CarStage::Exit &&
          static_cast<int>(cars[i].route.exit) == exitValue) {
        indices.push_back(i);
      }
    }
    std::sort(indices.begin(), indices.end(), [&](std::size_t a, std::size_t b) {
      return cars[a].progress - cars[a].route.curveLength >
             cars[b].progress - cars[b].route.curveLength;
    });
    for (std::size_t i = 1; i < indices.size(); ++i) {
      const Car &leader = cars[indices[i - 1]];
      limits[indices[i]] = std::min(
          limits[indices[i]], cars[indices[i]].route.curveLength +
                                  (leader.progress - leader.route.curveLength) -
                                  CAR_FOLLOWING_GAP);
    }
  }

  for (std::size_t i = 0; i < cars.size(); ++i) {
    Car &car = cars[i];
    if (car.stage == CarStage::Done) {
      continue;
    }
    const float oldProgress = car.progress;
    float desiredSpeed = speedLimitFor(car);
    if (std::isfinite(limits[i])) {
      const float remaining = std::max(0.0F, limits[i] - car.progress);
      desiredSpeed = std::min(desiredSpeed, std::sqrt(2.0F * CAR_BRAKING * remaining));
    }

    float newSpeed = car.speed;
    if (desiredSpeed > newSpeed) {
      newSpeed = std::min(desiredSpeed, newSpeed + CAR_ACCELERATION * timeStep);
    } else {
      newSpeed = std::max(desiredSpeed, newSpeed - CAR_BRAKING * timeStep);
    }
    float movement = newSpeed * timeStep;
    if (std::isfinite(limits[i])) {
      movement = std::min(movement, std::max(0.0F, limits[i] - car.progress));
    }
    car.progress += movement;
    car.speed = movement > 1.0e-6F ? movement / timeStep : 0.0F;

    if (oldProgress <= CAR_STOP_PROGRESS + 1.0e-5F &&
        car.progress > CAR_STOP_PROGRESS + 1.0e-5F &&
        !vehicleGreen(car.route.approach, signals)) {
      ++metrics.carRedViolations;
    }
  }

  if (reservationOwner >= 0) {
    for (Car &car : cars) {
      if (car.id != reservationOwner) {
        continue;
      }
      if (car.progress >= car.route.curveLength + CLEAR_CONFLICT_DISTANCE) {
        car.stage = CarStage::Exit;
        reservationOwner = -1;
      }
      break;
    }
  }

  for (Car &car : cars) {
    if (car.stage == CarStage::Done) {
      continue;
    }
    const float outboundDistance = car.progress - car.route.curveLength;
    if (outboundDistance >= WORLD_BOUND + 3.0F - ROAD_HALF_WIDTH) {
      car.stage = CarStage::Done;
      car.speed = 0.0F;
      countCarCompletion(car, metrics);
    }
  }
}

void writeFrame(std::ofstream &out, int step, float time, const Signals &signals,
                const std::vector<Walker> &walkers, const std::vector<Car> &cars,
                const RVO::RVOSimulator &sim) {
  for (const Walker &walker : walkers) {
    const Vec2 position = walkerPosition(sim, walker);
    const RVO::Vector2 velocity = sim.getAgentVelocity(walker.agentIndex);
    const float heading = std::atan2(velocity.y(), velocity.x());
    out << step << ',' << std::fixed << std::setprecision(3) << time << ','
        << walker.agentIndex << ','
        << (walker.kind == Kind::Bicycle ? "bike" : "pedestrian") << ','
        << position.x << ',' << position.y << ',' << (walker.done ? 1 : 0) << ','
        << (walker.active && !walker.done ? 1 : 0) << ',' << signals.northSouth << ','
        << signals.eastWest << ',' << signals.vulnerable << ',' << heading
        << ",cross,marked_crossing\n";
  }
  for (const Car &car : cars) {
    const Pose pose = poseAt(car.route, car.progress);
    out << step << ',' << std::fixed << std::setprecision(3) << time << ',' << car.id
        << ",car," << pose.position.x << ',' << pose.position.y << ','
        << (car.stage == CarStage::Done ? 1 : 0) << ','
        << (car.stage != CarStage::Done ? 1 : 0) << ',' << signals.northSouth << ','
        << signals.eastWest << ',' << signals.vulnerable << ',' << pose.heading << ','
        << turnName(car.route.turn) << ',' << approachName(car.route.approach) << '\n';
  }
}

} // namespace

SignalState signalStateAt(float timeSeconds) { return signalsAt(timeSeconds); }

bool SimulationResult::safe() const {
  return metrics.pedestrianRedViolations == 0 && metrics.carRedViolations == 0 &&
         metrics.forbiddenAreaViolations == 0 && metrics.vulnerableOverlaps == 0 &&
         metrics.carOverlaps == 0 && metrics.carVulnerableOverlaps == 0;
}

SimulationResult runSimulation(const SimulationConfig &config, std::ostream *log) {
  if (config.walkers < 0 || config.cars < 0 || config.steps < 1 ||
      config.timeStep <= 0.0F || config.csvStride < 1) {
    throw std::invalid_argument("invalid simulation configuration");
  }

  std::mt19937 random(config.seed);
  std::uniform_real_distribution<float> jitter(-0.22F, 0.22F);
  std::uniform_real_distribution<float> pedestrianSpeed(1.05F, 1.48F);
  std::uniform_real_distribution<float> bicycleSpeed(1.65F, 2.25F);
  std::exponential_distribution<float> arrivalGap(1.0F / 3.0F);

  RVO::RVOSimulator simulator;
  simulator.setTimeStep(config.timeStep);
  simulator.setAgentDefaults(5.0F, 24U, 3.0F, 3.5F, 0.34F, 1.3F);
  addForbiddenRoadObstacles(simulator);

  std::vector<Walker> walkers;
  walkers.reserve(static_cast<std::size_t>(config.walkers));
  std::vector<Vec2> initialWalkerPositions;
  initialWalkerPositions.reserve(static_cast<std::size_t>(config.walkers));
  std::array<float, 8> nextArrival{};
  for (int i = 0; i < config.walkers; ++i) {
    const bool bicycle = i % 5 == 0;
    const float radius = bicycle ? 0.52F : 0.34F;
    const int stream = i % 8;
    const float preferredSpeed = bicycle ? bicycleSpeed(random) : pedestrianSpeed(random);
    const float maxSpeed = preferredSpeed * 1.12F;
    nextArrival[static_cast<std::size_t>(stream)] += 0.75F + arrivalGap(random);
    const float spawnTime = nextArrival[static_cast<std::size_t>(stream)];
    const int armValue = (stream / 2) % 4;
    const int direction = stream % 2 == 0 ? 1 : -1;
    const int queueIndex = i / 8;
    const Approach arm = static_cast<Approach>(armValue);
    const bool moveAlongY = arm == Approach::East || arm == Approach::West;
    const float crossingCoordinate =
        (arm == Approach::North || arm == Approach::East ? 1.0F : -1.0F) *
        (CROSSING_CENTER + jitter(random));
    float spawnDistance =
        CURB_LINE + 0.85F + static_cast<float>(queueIndex) * 1.35F;
    const float goalAlong =
        direction * (CURB_LINE + 1.05F + static_cast<float>(queueIndex) * 1.35F);
    Vec2 start;
    bool spawnConflict = false;
    do {
      const float startAlong = -direction * spawnDistance;
      start = moveAlongY ? Vec2{crossingCoordinate, startAlong}
                         : Vec2{startAlong, crossingCoordinate};
      spawnConflict = false;
      for (std::size_t previous = 0; previous < initialWalkerPositions.size(); ++previous) {
        if (length(start - initialWalkerPositions[previous]) <
            radius + walkers[previous].radius + 0.12F) {
          spawnConflict = true;
          spawnDistance += 0.65F;
          break;
        }
      }
    } while (spawnConflict);
    const Vec2 goal = moveAlongY ? Vec2{crossingCoordinate, goalAlong}
                                : Vec2{goalAlong, crossingCoordinate};
    const Vec2 inactivePosition{1500.0F + static_cast<float>(i) * 2.0F,
                                1500.0F + static_cast<float>(stream) * 2.0F};
    const std::size_t agent =
        simulator.addAgent(RVO::Vector2(inactivePosition.x, inactivePosition.y));
    simulator.setAgentRadius(agent, 0.02F);
    simulator.setAgentMaxSpeed(agent, 0.0F);
    walkers.push_back({agent, bicycle ? Kind::Bicycle : Kind::Pedestrian,
                       start, goal, crossingCoordinate, moveAlongY ? 0 : 1,
                       direction, radius, preferredSpeed, maxSpeed, spawnTime,
                       false, false, false, false});
    initialWalkerPositions.push_back(start);
  }

  std::vector<Car> cars;
  cars.reserve(static_cast<std::size_t>(config.cars));
  for (int i = 0; i < config.cars; ++i) {
    const Approach approach = static_cast<Approach>(i % 4);
    const int queueIndex = i / 4;
    const Turn turn = static_cast<Turn>(queueIndex % 3);
    const float radialDistance = 15.0F + static_cast<float>(queueIndex) * 7.0F;
    cars.push_back({10000 + i, makeRoute(approach, turn),
                    ROAD_HALF_WIDTH - radialDistance});
  }

  std::ofstream output;
  if (!config.csvPath.empty()) {
    output.open(config.csvPath);
    if (!output) {
      throw std::runtime_error("cannot write " + config.csvPath);
    }
    output << "step,time,id,type,x,y,finished,active,ns_green,ew_green,ped_green,heading,"
              "movement,approach\n";
    writeFrame(output, 0, 0.0F, signalsAt(0.0F), walkers, cars, simulator);
  }

  SimulationResult result;
  int reservationOwner = -1;
  auto completeWalker = [&](Walker &walker) {
    if (walker.done) {
      return;
    }
    walker.done = true;
    walker.active = false;
    ++result.metrics.completedPeople;
    const float retiredX = 2500.0F + static_cast<float>(walker.agentIndex) * 2.0F;
    simulator.setAgentPosition(walker.agentIndex, RVO::Vector2(retiredX, 2500.0F));
    simulator.setAgentRadius(walker.agentIndex, 0.02F);
    simulator.setAgentMaxSpeed(walker.agentIndex, 0.0F);
    simulator.setAgentPrefVelocity(walker.agentIndex, RVO::Vector2(0.0F, 0.0F));
    simulator.setAgentVelocity(walker.agentIndex, RVO::Vector2(0.0F, 0.0F));
  };
  validateState(walkers, cars, simulator, result.metrics);

  for (int step = 1; step <= config.steps; ++step) {
    const float intervalStart = static_cast<float>(step - 1) * config.timeStep;
    const Signals signals = signalsAt(intervalStart);

    for (Walker &walker : walkers) {
      if (walker.active || walker.done || walker.spawnTime > intervalStart) {
        continue;
      }
      bool spawnIsClear = true;
      for (const Walker &other : walkers) {
        if (!other.active || other.done || other.agentIndex == walker.agentIndex) {
          continue;
        }
        if (length(walker.start - walkerPosition(simulator, other)) <
            walker.radius + other.radius + 0.25F) {
          spawnIsClear = false;
          break;
        }
      }
      if (!spawnIsClear) {
        continue;
      }
      simulator.setAgentPosition(
          walker.agentIndex, RVO::Vector2(walker.start.x, walker.start.y));
      simulator.setAgentRadius(walker.agentIndex, walker.radius + 0.08F);
      simulator.setAgentMaxSpeed(walker.agentIndex, walker.maxSpeed);
      simulator.setAgentVelocity(walker.agentIndex, RVO::Vector2(0.0F, 0.0F));
      walker.active = true;
    }

    const bool vulnerableConflict = vulnerableUserInConflict(walkers, simulator);

    updateCars(cars, signals, config.timeStep, reservationOwner,
               vulnerableConflict, result.metrics);

    const bool entryPermission = signals.vulnerable && reservationOwner < 0;
    std::vector<bool> allowedThisStep(walkers.size(), false);
    for (std::size_t i = 0; i < walkers.size(); ++i) {
      Walker &walker = walkers[i];
      if (!walker.active || walker.done) {
        simulator.setAgentPrefVelocity(walker.agentIndex, RVO::Vector2(0.0F, 0.0F));
        continue;
      }
      const Vec2 position = walkerPosition(simulator, walker);
      const float along = walkerAlong(position, walker);
      const float directedAlong = walker.direction * along;
      if (walker.entered && directedAlong >= CURB_LINE) {
        walker.cleared = true;
      }

      const Vec2 deltaToGoal = walker.goal - position;
      if (length(deltaToGoal) < 0.28F) {
        completeWalker(walker);
        continue;
      }

      Vec2 target = walker.goal;
      const float lateral = walker.axis == 0 ? position.x : position.y;
      const float sign = walker.crossingCoordinate >= 0.0F ? 1.0F : -1.0F;
      const float signedLateral = sign * lateral;
      const bool alignedWithCrossing =
          signedLateral >= CROSSING_CENTER - CROSSING_HALF_WIDTH + walker.radius &&
          signedLateral <= CROSSING_CENTER + CROSSING_HALF_WIDTH - walker.radius;
      const bool mayEnter = entryPermission && alignedWithCrossing;
      if (!walker.entered && !mayEnter) {
        target = position;
        if (walker.axis == 0) {
          target.x = walker.crossingCoordinate;
          target.y = -walker.direction * (CURB_LINE + 0.08F);
        } else {
          target.y = walker.crossingCoordinate;
          target.x = -walker.direction * (CURB_LINE + 0.08F);
        }
      }

      const Vec2 delta = target - position;
      const bool waitingAtGate = !walker.entered && !mayEnter &&
                                 directedAlong >= -CURB_LINE - 0.16F &&
                                 std::fabs(lateral - walker.crossingCoordinate) < 0.08F;
      RVO::Vector2 preferred(0.0F, 0.0F);
      if (!waitingAtGate && length(delta) > 0.05F) {
        const Vec2 direction = normalized(delta);
        preferred = RVO::Vector2(direction.x * walker.preferredSpeed,
                                 direction.y * walker.preferredSpeed);
      }
      simulator.setAgentPrefVelocity(walker.agentIndex, preferred);
      allowedThisStep[i] = !walker.entered && mayEnter;
    }

    if (!walkers.empty()) {
      simulator.doStep();
    }

    for (std::size_t i = 0; i < walkers.size(); ++i) {
      Walker &walker = walkers[i];
      if (!walker.active || walker.done) {
        continue;
      }
      Vec2 position = walkerPosition(simulator, walker);
      bool positionAdjusted = false;
      float along = walkerAlong(position, walker);
      float directedAlong = walker.direction * along;

      if (!walker.entered && !allowedThisStep[i] && directedAlong > -CURB_LINE) {
        if (walker.axis == 0) {
          position.y = -walker.direction * CURB_LINE;
        } else {
          position.x = -walker.direction * CURB_LINE;
        }
        positionAdjusted = true;
        along = walkerAlong(position, walker);
        directedAlong = walker.direction * along;
      }

      if (positionAdjusted) {
        simulator.setAgentPosition(walker.agentIndex,
                                   RVO::Vector2(position.x, position.y));
      }
      if (!walker.entered && !allowedThisStep[i] &&
          directedAlong >= -CURB_LINE - 1.0e-5F) {
        simulator.setAgentVelocity(walker.agentIndex, RVO::Vector2(0.0F, 0.0F));
      }

      if (!walker.entered && allowedThisStep[i] && directedAlong >= -CURB_LINE) {
        walker.entered = true;
      }
      if (walker.entered && directedAlong >= CURB_LINE) {
        walker.cleared = true;
      }
      if (length(walker.goal - position) < 0.28F) {
        completeWalker(walker);
      }
    }

    validateState(walkers, cars, simulator, result.metrics);

    result.actualSteps = step;
    const bool everyoneCompleted =
        result.metrics.completedPeople == static_cast<int>(walkers.size()) &&
        result.metrics.completedCars == static_cast<int>(cars.size());
    const bool shouldStop = config.stopWhenComplete && everyoneCompleted;
    if (output &&
        (step % config.csvStride == 0 || step == config.steps || shouldStop)) {
      writeFrame(output, step, static_cast<float>(step) * config.timeStep,
                 signals, walkers, cars, simulator);
    }
    if (shouldStop) {
      break;
    }
  }

  result.simulatedSeconds = static_cast<float>(result.actualSteps) * config.timeStep;
  if (result.metrics.minimumVulnerableClearance > 1.0e8F) {
    result.metrics.minimumVulnerableClearance = 0.0F;
  }

  if (log != nullptr) {
    *log << "Intersection simulation completed.\n"
         << "Pedestrians+bikes: " << walkers.size()
         << " | completed: " << result.metrics.completedPeople << '\n'
         << "Cars: " << cars.size() << " | completed: " << result.metrics.completedCars
         << " (straight=" << result.metrics.completedStraight
         << ", right=" << result.metrics.completedRight
         << ", left=" << result.metrics.completedLeft << ")\n"
         << "Safety violations: red(car=" << result.metrics.carRedViolations
         << ", vulnerable=" << result.metrics.pedestrianRedViolations
         << "), forbidden=" << result.metrics.forbiddenAreaViolations
         << ", overlaps(vulnerable=" << result.metrics.vulnerableOverlaps
         << ", car=" << result.metrics.carOverlaps
         << ", mixed=" << result.metrics.carVulnerableOverlaps
         << "), min_clearance=" << result.metrics.minimumVulnerableClearance << " m\n"
         << "Signal plan: NS 0-16 s, all-red 16-19 s, EW 19-35 s, "
            "all-red 35-38 s, pedestrians 38-51 s, all-red 51-56 s\n"
         << "Simulated seconds: " << result.simulatedSeconds
         << " | steps: " << result.actualSteps
         << " | everyone completed: "
         << ((result.metrics.completedPeople == static_cast<int>(walkers.size()) &&
              result.metrics.completedCars == static_cast<int>(cars.size()))
                 ? "yes"
                 : "no")
         << '\n';
    if (!config.csvPath.empty()) {
      *log << "Saved " << config.csvPath << '\n';
    }
  }
  return result;
}

} // namespace smart
