#include "ECS.hpp"

class Node : public ecs::Entity
{
public:
  ENTITY(Node, ecs::Entity)

  void release() override { ecs::DestroyEntity(this); }

  struct Position { float x = 0, y = 0; };
  COMPONENT(Position, position)
};

class Movable : public Node
{
public:
  ENTITY(Movable, Node)

  struct Velocity { float dx = 1, dy = 1; };
  COMPONENT(Velocity, velocity)
};

int main()
{
  Node *a = Node::create();
  Movable *b = Movable::create();

  a->position()->x = 10;
  b->position()->y = 10;
  b->velocity()->dx = 2;

  for (auto [pos, vel] : ecs::View<Movable, Node::Position, Movable::Velocity>())
  {
    pos->x += vel->dx;
    pos->y += vel->dy;
  }
  return a->position()->x == 10 && b->position()->y == 11 ? 0 : 1;
}
