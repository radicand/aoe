#include "../game.hpp"

namespace aoe {

EntityTask::EntityTask(IdPoolRef ref, uint32_t x, uint32_t y) : type(EntityTaskType::move), ref1(ref), ref2(invalid_ref), x(x), y(y), info_type(0), info_value(0) {}

EntityTask::EntityTask(EntityTaskType type, IdPoolRef ref1, IdPoolRef ref2) : type(type), ref1(ref1), ref2(ref2), x(0), y(0), info_type(0), info_value(0) {}

EntityTask::EntityTask(IdPoolRef ref, EntityType t) : type(EntityTaskType::train_unit), ref1(ref), ref2(invalid_ref), x(0), y(0), info_type((unsigned)EntityIconType::unit), info_value((unsigned)t) {}

EntityTask::EntityTask(IdPoolRef ref, EntityType building, uint32_t x, uint32_t y) : type(EntityTaskType::place_building), ref1(ref), ref2(invalid_ref), x(x), y(y), info_type((unsigned)EntityIconType::building), info_value((unsigned)building) {}

EntityTask EntityTask::research_task(IdPoolRef ref, unsigned tech) {
	EntityTask task(ref, EntityType::villager);
	task.type = EntityTaskType::research;
	task.info_type = (unsigned)EntityIconType::building;
	task.info_value = tech;
	return task;
}

EntityTask EntityTask::cancel_train_task(IdPoolRef ref, unsigned slot) {
	EntityTask task(EntityTaskType::cancel_train, ref, invalid_ref);
	task.info_value = slot;
	return task;
}

EntityTask EntityTask::rally_task(IdPoolRef ref, bool set, uint32_t x, uint32_t y) {
	EntityTask task(ref, x, y);
	task.type = EntityTaskType::set_rally;
	task.info_value = set ? 1 : 0;
	return task;
}

}
